#include "xrandr_snapshot.h"

#include <X11/extensions/Xrandr.h>
#include <X11/Xresource.h>
#include <math.h>
#include <string.h>

#define MC_TOPOLOGY_MAX_TOTAL_MODES \
    (MC_TOPOLOGY_MAX_OUTPUTS * MC_TOPOLOGY_MAX_MODES)
#define MC_XRESOURCES_MAX_BYTES (1024U * 1024U)

struct _McXrandrSnapshot {
    McTopologyInput topology;
    McTopologyMonitor monitors[MC_TOPOLOGY_MAX_MONITORS];
    McTopologyOutput outputs[MC_TOPOLOGY_MAX_OUTPUTS];
    McTopologyMode modes[MC_TOPOLOGY_MAX_TOTAL_MODES];
    RROutput output_ids[MC_TOPOLOGY_MAX_OUTPUTS];
    gchar **monitor_output_names[MC_TOPOLOGY_MAX_MONITORS];
    GPtrArray *strings;
    gint monitor_count;
    gint output_count;
    gint mode_count;
    guint randr_major;
    guint randr_minor;
    gboolean global_xft_dpi_available;
    gdouble global_xft_dpi;
};

gboolean mc_xrandr_parse_global_xft_dpi(const gchar *resources,
                                       gsize resources_length,
                                       gdouble *dpi)
{
    if (!resources || !dpi || !resources_length ||
        resources_length > MC_XRESOURCES_MAX_BYTES ||
        memchr(resources, '\0', resources_length))
        return FALSE;
    gchar *bounded = g_strndup(resources, resources_length);
    if (!bounded) return FALSE;
    XrmInitialize();
    XrmDatabase database = XrmGetStringDatabase(bounded);
    g_free(bounded);
    if (!database) return FALSE;
    XrmValue value = {0};
    char *type = NULL;
    gboolean valid = FALSE;
    if (XrmGetResource(database, "Xft.dpi", "Xft.Dpi", &type, &value) &&
        value.addr && value.size > 0U && value.size <= 64U) {
        gchar *text = g_strndup(value.addr, value.size);
        if (text) {
            gchar *end = NULL;
            gdouble parsed = g_ascii_strtod(text, &end);
            while (end && g_ascii_isspace(*end)) end++;
            if (end && end != text && *end == '\0' && isfinite(parsed) &&
                parsed >= 20.0 && parsed <= 1000.0) {
                *dpi = parsed;
                valid = TRUE;
            }
            g_free(text);
        }
    }
    XrmDestroyDatabase(database);
    return valid;
}

static gboolean snapshot_error(GError **error, const gchar *message)
{
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, message);
    return FALSE;
}

static gchar *save_string(McXrandrSnapshot *snapshot, const gchar *value,
                          GError **error)
{
    if (!value || !value[0] || strlen(value) > MC_TOPOLOGY_NAME_MAX_BYTES ||
        !g_utf8_validate(value, -1, NULL)) {
        snapshot_error(error, "RandR returned an invalid or overlong name");
        return NULL;
    }
    gchar *copy = g_strdup(value);
    if (!copy) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to copy RandR name");
        return NULL;
    }
    g_ptr_array_add(snapshot->strings, copy);
    return copy;
}

static const gchar *find_output_name(const McXrandrSnapshot *snapshot,
                                     RROutput id)
{
    for (gint i = 0; i < snapshot->output_count; i++) {
        if (snapshot->output_ids[i] == id)
            return snapshot->outputs[i].name;
    }
    return NULL;
}

static guint rotation_degrees(Rotation rotation)
{
    /* Some X servers report the unrotated CRTC with no rotation bit set. */
    if (rotation == 0) return 0U;
    if (rotation & ~(RR_Rotate_0 | RR_Rotate_90 | RR_Rotate_180 |
                     RR_Rotate_270 | RR_Reflect_X | RR_Reflect_Y))
        return G_MAXUINT;
    switch (rotation & (RR_Rotate_0 | RR_Rotate_90 |
                        RR_Rotate_180 | RR_Rotate_270)) {
    case RR_Rotate_0: return 0U;
    case RR_Rotate_90: return 90U;
    case RR_Rotate_180: return 180U;
    case RR_Rotate_270: return 270U;
    default: return G_MAXUINT;
    }
}

static gchar *find_mode_name(McXrandrSnapshot *snapshot,
                             GHashTable *mode_index, RRMode id,
                             GError **error)
{
    XRRModeInfo *mode = g_hash_table_lookup(mode_index,
                                             GSIZE_TO_POINTER((gsize)id));
    if (!mode || !mode->name || mode->nameLength <= 0 ||
        mode->nameLength > (int)MC_TOPOLOGY_NAME_MAX_BYTES)
        return NULL;
    gchar *raw = g_strndup(mode->name, (gsize)mode->nameLength);
    gchar *name = raw ? save_string(snapshot, raw, error) : NULL;
    g_free(raw);
    return name;
}

static gboolean append_monitor(McXrandrSnapshot *snapshot, const gchar *name,
                               gint x, gint y, guint width, guint height,
                               guint physical_width_mm,
                               guint physical_height_mm,
                               gboolean primary,
                               const RROutput *output_ids, gint output_count,
                               Rotation rotation,
                               GError **error)
{
    if (snapshot->monitor_count >= (gint)MC_TOPOLOGY_MAX_MONITORS ||
        output_count < 0 || output_count > (gint)MC_TOPOLOGY_MAX_OUTPUTS ||
        (output_count && !output_ids))
        return snapshot_error(error, "RandR monitor count exceeds API bounds");
    gint index = snapshot->monitor_count;
    gchar *stored_name = save_string(snapshot, name, error);
    if (!stored_name) return FALSE;
    gchar **names = g_try_new0(gchar *, (gsize)output_count);
    if (output_count && !names) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate monitor output references");
        return FALSE;
    }
    for (gint i = 0; i < output_count; i++) {
        const gchar *output_name = find_output_name(snapshot, output_ids[i]);
        if (!output_name) {
            g_free(names);
            return snapshot_error(error,
                                  "RandR monitor references an unknown output");
        }
        names[i] = (gchar *)output_name;
    }
    snapshot->monitor_output_names[index] = names;
    snapshot->monitors[index] = (McTopologyMonitor){
        stored_name, x, y, width, height, output_count > 0, primary,
        rotation_degrees(rotation), (rotation & RR_Reflect_X) != 0,
        (rotation & RR_Reflect_Y) != 0,
        (guint)output_count, (const gchar *const *)names,
        physical_width_mm, physical_height_mm
    };
    snapshot->monitor_count++;
    return TRUE;
}

static gboolean collect_outputs(McXrandrSnapshot *snapshot, Display *display,
                                Window root, XRRScreenResources *resources,
                                GError **error)
{
    if (resources->noutput < 0 ||
        resources->noutput > (int)MC_TOPOLOGY_MAX_OUTPUTS)
        return snapshot_error(error, "RandR output count exceeds API bounds");
    GHashTable *mode_index = g_hash_table_new(g_direct_hash, g_direct_equal);
    if (!mode_index) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate RandR mode index");
        return FALSE;
    }
    for (int i = 0; i < resources->nmode; i++) {
        gpointer key = GSIZE_TO_POINTER((gsize)resources->modes[i].id);
        if (g_hash_table_contains(mode_index, key)) {
            snapshot_error(error, "RandR mode identifiers are duplicated");
            g_hash_table_unref(mode_index);
            return FALSE;
        }
        g_hash_table_insert(mode_index, key, &resources->modes[i]);
    }
    for (int i = 0; i < resources->noutput; i++) {
        XRROutputInfo *info = XRRGetOutputInfo(display, resources,
                                                resources->outputs[i]);
        if (!info) {
            snapshot_error(error, "RandR output query failed");
            g_hash_table_unref(mode_index);
            return FALSE;
        }
        if (!info->name || info->nameLen <= 0 ||
            info->nameLen > (int)MC_TOPOLOGY_NAME_MAX_BYTES ||
            info->nmode < 0 || info->nmode > (int)MC_TOPOLOGY_MAX_MODES ||
            (info->nmode && !info->modes) ||
            snapshot->mode_count + info->nmode >
                (int)MC_TOPOLOGY_MAX_TOTAL_MODES) {
            XRRFreeOutputInfo(info);
            snapshot_error(error, "RandR output exceeds API bounds");
            g_hash_table_unref(mode_index);
            return FALSE;
        }
        gchar *raw_name = g_strndup(info->name, (gsize)info->nameLen);
        gchar *name = raw_name ? save_string(snapshot, raw_name, error) : NULL;
        g_free(raw_name);
        if (!name) {
            XRRFreeOutputInfo(info);
            g_hash_table_unref(mode_index);
            return FALSE;
        }
        McTopologyOutput *output = &snapshot->outputs[snapshot->output_count++];
        snapshot->output_ids[snapshot->output_count - 1] = resources->outputs[i];
        output->name = name;
        output->mode_count = (guint)info->nmode;
        output->mode_offset = (guint)snapshot->mode_count;
        output->active = info->connection == RR_Connected && info->crtc != None;
        output->current_mode = NULL;
        output->provider_name = NULL;
        output->current_transform_state = NULL;
        if (output->active) {
            XRRCrtcInfo *crtc = XRRGetCrtcInfo(display, resources, info->crtc);
            if (!crtc) {
                XRRFreeOutputInfo(info);
                snapshot_error(error, "RandR active CRTC query failed");
                g_hash_table_unref(mode_index);
                return FALSE;
            }
            output->current_mode = find_mode_name(snapshot, mode_index,
                                                   crtc->mode, error);
            XRRFreeCrtcInfo(crtc);
            if (!output->current_mode) {
                XRRFreeOutputInfo(info);
                if (!error || !*error)
                    snapshot_error(error, "RandR active output mode is invalid");
                g_hash_table_unref(mode_index);
                return FALSE;
            }
            if (snapshot->randr_major > 1U ||
                (snapshot->randr_major == 1U && snapshot->randr_minor >= 3U)) {
                XRRCrtcTransformAttributes *attributes = NULL;
                if (XRRGetCrtcTransform(display, info->crtc, &attributes) != 0 &&
                    attributes) {
                    XTransform identity = {{{0}}};
                    for (gsize diagonal = 0; diagonal < 3U; diagonal++)
                        identity.matrix[diagonal][diagonal] = 1 << 16;
                    output->current_transform_state =
                        memcmp(&attributes->currentTransform, &identity,
                               sizeof(identity)) == 0
                            ? "identity" : "non-identity";
                    XFree(attributes);
                }
            }
        }
        for (int j = 0; j < info->nmode; j++) {
            XRRModeInfo *mode_info = g_hash_table_lookup(mode_index,
                GSIZE_TO_POINTER((gsize)info->modes[j]));
            if (!mode_info) {
                XRRFreeOutputInfo(info);
                snapshot_error(error, "RandR mode reference is invalid");
                g_hash_table_unref(mode_index);
                return FALSE;
            }
            if (!mode_info->name || mode_info->nameLength <= 0 ||
                mode_info->nameLength > (int)MC_TOPOLOGY_NAME_MAX_BYTES) {
                XRRFreeOutputInfo(info);
                snapshot_error(error, "RandR mode name exceeds API bounds");
                g_hash_table_unref(mode_index);
                return FALSE;
            }
            gchar *raw_mode_name = g_strndup(mode_info->name,
                                               (gsize)mode_info->nameLength);
            gchar *mode_name = raw_mode_name ? save_string(snapshot,
                raw_mode_name, error) : NULL;
            g_free(raw_mode_name);
            if (!mode_name) {
                XRRFreeOutputInfo(info);
                g_hash_table_unref(mode_index);
                return FALSE;
            }
            snapshot->modes[snapshot->mode_count++] = (McTopologyMode){
                mode_name, mode_info->width, mode_info->height,
                mode_info->dotClock, mode_info->hTotal, mode_info->vTotal
            };
        }
        XRRFreeOutputInfo(info);
    }
    g_hash_table_unref(mode_index);
    (void)root;
    return TRUE;
}

static gboolean monitor_rotation(Display *display,
                                 XRRScreenResources *resources,
                                 const RROutput *outputs, gint output_count,
                                 Rotation *rotation, GError **error)
{
    *rotation = RR_Rotate_0;
    gboolean have_rotation = FALSE;
    for (gint i = 0; i < output_count; i++) {
        XRROutputInfo *output = XRRGetOutputInfo(display, resources, outputs[i]);
        if (!output) return snapshot_error(error, "RandR output query failed");
        if (output->crtc != None) {
            XRRCrtcInfo *crtc = XRRGetCrtcInfo(display, resources, output->crtc);
            XRRFreeOutputInfo(output);
            if (!crtc) return snapshot_error(error, "RandR CRTC query failed");
            if (have_rotation && crtc->rotation != *rotation) {
                XRRFreeCrtcInfo(crtc);
                return snapshot_error(error,
                    "RandR monitor outputs have inconsistent transforms");
            }
            *rotation = crtc->rotation;
            have_rotation = TRUE;
            XRRFreeCrtcInfo(crtc);
        } else {
            XRRFreeOutputInfo(output);
        }
    }
    return TRUE;
}

static gboolean collect_randr15_monitors(McXrandrSnapshot *snapshot,
                                         Display *display, Window root,
                                         XRRScreenResources *resources,
                                         GError **error)
{
    int count = 0;
    XRRMonitorInfo *monitors = XRRGetMonitors(display, root, True, &count);
    if (!monitors && count != 0)
        return snapshot_error(error, "RandR monitor query failed");
    if (count < 0 || count > (int)MC_TOPOLOGY_MAX_MONITORS) {
        if (monitors) XRRFreeMonitors(monitors);
        return snapshot_error(error, "RandR monitor count exceeds API bounds");
    }
    gboolean ok = TRUE;
    for (int i = 0; i < count && ok; i++) {
        if (monitors[i].noutput < 0 ||
            monitors[i].noutput > (int)MC_TOPOLOGY_MAX_OUTPUTS) {
            ok = snapshot_error(error,
                                "RandR monitor output count exceeds API bounds");
            break;
        }
        char *atom_name = XGetAtomName(display, monitors[i].name);
        if (!atom_name) {
            ok = snapshot_error(error, "RandR monitor name is unavailable");
            break;
        }
        gchar *name = g_strdup(atom_name);
        XFree(atom_name);
        if (!name) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                                "Unable to allocate RandR monitor name");
            ok = FALSE;
            break;
        }
        Rotation rotation = RR_Rotate_0;
        ok = monitor_rotation(display, resources, monitors[i].outputs,
                              monitors[i].noutput, &rotation, error);
        if (ok) ok = append_monitor(snapshot, name, monitors[i].x, monitors[i].y,
            monitors[i].width, monitors[i].height,
            (guint)MAX(monitors[i].mwidth, 0),
            (guint)MAX(monitors[i].mheight, 0), monitors[i].primary,
            monitors[i].outputs,
            monitors[i].noutput, rotation, error);
        g_free(name);
    }
    if (monitors) XRRFreeMonitors(monitors);
    return ok;
}

static gboolean collect_crtc_fallback(McXrandrSnapshot *snapshot,
                                      Display *display, Window root,
                                      XRRScreenResources *resources,
                                      GError **error)
{
    for (int i = 0; i < resources->ncrtc; i++) {
        XRRCrtcInfo *crtc = XRRGetCrtcInfo(display, resources,
                                           resources->crtcs[i]);
        if (!crtc) return snapshot_error(error, "RandR CRTC query failed");
        if (crtc->mode != None && crtc->noutput > 0) {
            gchar *name = g_strdup_printf("crtc-%lu", resources->crtcs[i]);
            gboolean ok = name && append_monitor(snapshot, name, crtc->x,
                crtc->y, crtc->width, crtc->height, 0, 0, FALSE, crtc->outputs,
                crtc->noutput, crtc->rotation, error);
            g_free(name);
            XRRFreeCrtcInfo(crtc);
            if (!ok) return FALSE;
        } else {
            XRRFreeCrtcInfo(crtc);
        }
    }
    (void)root;
    return TRUE;
}

McXrandrSnapshot *mc_xrandr_snapshot_new(Display *display, Window root,
                                         GError **error)
{
    if (!display) {
        snapshot_error(error, "An X display connection is required");
        return NULL;
    }
    int event_base = 0, error_base = 0, major = 1, minor = 2;
    if (!XRRQueryExtension(display, &event_base, &error_base) ||
        !XRRQueryVersion(display, &major, &minor)) {
        snapshot_error(error, "RandR extension is unavailable");
        return NULL;
    }
    if (major < 1 || minor < 0) {
        snapshot_error(error, "RandR returned an invalid negotiated version");
        return NULL;
    }
    /* GetScreenResourcesCurrent is a RandR 1.3 request. The older full
     * resource query is required for servers that negotiated only 1.2. */
    XRRScreenResources *resources = major > 1 ||
        (major == 1 && minor >= 3)
        ? XRRGetScreenResourcesCurrent(display, root)
        : XRRGetScreenResources(display, root);
    if (!resources) {
        snapshot_error(error, "RandR screen resources are unavailable");
        return NULL;
    }
    if (resources->nmode < 0 || resources->ncrtc < 0 ||
        resources->nmode > (int)MC_TOPOLOGY_MAX_TOTAL_MODES ||
        resources->ncrtc > (int)MC_TOPOLOGY_MAX_OUTPUTS ||
        (resources->nmode && !resources->modes) ||
        (resources->ncrtc && !resources->crtcs) ||
        (resources->noutput && !resources->outputs)) {
        XRRFreeScreenResources(resources);
        snapshot_error(error, "RandR screen resources exceed API bounds");
        return NULL;
    }
    McXrandrSnapshot *snapshot = g_try_new0(McXrandrSnapshot, 1);
    if (!snapshot) {
        XRRFreeScreenResources(resources);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate RandR snapshot");
        return NULL;
    }
    snapshot->strings = g_ptr_array_new_with_free_func(g_free);
    snapshot->randr_major = (guint)major;
    snapshot->randr_minor = (guint)minor;
    const gchar *resources_string = XResourceManagerString(display);
    if (resources_string) {
        const gchar *terminator = memchr(resources_string, '\0',
                                         MC_XRESOURCES_MAX_BYTES + 1U);
        if (terminator) {
            gsize resources_length = (gsize)(terminator - resources_string);
            snapshot->global_xft_dpi_available =
                mc_xrandr_parse_global_xft_dpi(resources_string,
                    resources_length, &snapshot->global_xft_dpi);
        }
    }
    if (!snapshot->strings || !collect_outputs(snapshot, display, root,
                                               resources, error)) {
        mc_xrandr_snapshot_free(snapshot);
        XRRFreeScreenResources(resources);
        return NULL;
    }
    gboolean ok;
    if (major > 1 || (major == 1 && minor >= 5))
        ok = collect_randr15_monitors(snapshot, display, root, resources, error);
    else
        ok = collect_crtc_fallback(snapshot, display, root, resources, error);
    XRRFreeScreenResources(resources);
    if (!ok) {
        mc_xrandr_snapshot_free(snapshot);
        return NULL;
    }
    snapshot->topology = (McTopologyInput){
        snapshot->monitors, (gsize)snapshot->monitor_count,
        snapshot->outputs, (gsize)snapshot->output_count,
        snapshot->modes, (gsize)snapshot->mode_count, NULL, 0,
        snapshot->randr_major, snapshot->randr_minor
    };
    if (!mc_topology_validate(&snapshot->topology, error)) {
        mc_xrandr_snapshot_free(snapshot);
        return NULL;
    }
    return snapshot;
}

const McTopologyInput *mc_xrandr_snapshot_get_topology(
    const McXrandrSnapshot *snapshot)
{
    return snapshot ? &snapshot->topology : NULL;
}

void mc_xrandr_snapshot_free(McXrandrSnapshot *snapshot)
{
    if (!snapshot) return;
    for (gint i = 0; i < snapshot->monitor_count; i++)
        g_free(snapshot->monitor_output_names[i]);
    if (snapshot->strings) g_ptr_array_free(snapshot->strings, TRUE);
    g_free(snapshot);
}

gboolean mc_xrandr_snapshot_get_global_xft_dpi(
    const McXrandrSnapshot *snapshot, gdouble *dpi)
{
    if (!snapshot || !dpi || !snapshot->global_xft_dpi_available)
        return FALSE;
    *dpi = snapshot->global_xft_dpi;
    return TRUE;
}
