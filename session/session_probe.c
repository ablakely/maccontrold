#include "session_probe.h"

#include "topology_variant.h"

#include <errno.h>
#include <string.h>
#include <unistd.h>

#define PROBE_MAX_ARGUMENTS 8U
#define PROBE_MAX_ARGUMENT_BYTES 256U

struct _McSessionProbe {
    gchar **argv;
};

static gboolean write_all_fd(gint fd, const guint8 *data, gsize length,
                             GError **error)
{
    while (length > 0U) {
        ssize_t written = write(fd, data, length);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) {
            g_set_error(error, G_IO_ERROR, g_io_error_from_errno(errno),
                        "Unable to write session probe response: %s",
                        g_strerror(errno));
            return FALSE;
        }
        data += (gsize)written;
        length -= (gsize)written;
    }
    return TRUE;
}

gboolean mc_session_probe_write_result(GVariant *result, gint fd,
                                        GError **error)
{
    if (!result || fd < 0 ||
        !g_variant_is_of_type(result, G_VARIANT_TYPE("a{sv}")) ||
        !g_variant_is_normal_form(result) ||
        g_variant_get_size(result) == 0U ||
        g_variant_get_size(result) > MC_TOPOLOGY_MAX_RESPONSE_BYTES) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Probe result is invalid or over the response limit");
        return FALSE;
    }
    GBytes *bytes = g_variant_get_data_as_bytes(result);
    gsize length = 0;
    const guint8 *data = g_bytes_get_data(bytes, &length);
    if (length == 0U || length > MC_TOPOLOGY_MAX_RESPONSE_BYTES) {
        g_bytes_unref(bytes);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Serialized probe result exceeds response bounds");
        return FALSE;
    }
    guint32 frame_length = GUINT32_TO_LE((guint32)length);
    gboolean ok = write_all_fd(fd, (const guint8 *)&frame_length,
                               sizeof(frame_length), error) &&
                  write_all_fd(fd, data, length, error);
    g_bytes_unref(bytes);
    return ok;
}

McSessionProbe *mc_session_probe_new(const gchar *executable,
    const gchar *const *arguments, GError **error)
{
    if (!executable || !g_path_is_absolute(executable) ||
        strlen(executable) > 4096U) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Probe executable path must be absolute and bounded");
        return NULL;
    }
    guint count = 0U;
    if (arguments) {
        while (arguments[count]) {
            if (count >= PROBE_MAX_ARGUMENTS ||
                strlen(arguments[count]) > PROBE_MAX_ARGUMENT_BYTES) {
                g_set_error_literal(error, G_IO_ERROR,
                    G_IO_ERROR_INVALID_ARGUMENT,
                    "Probe arguments exceed configured bounds");
                return NULL;
            }
            count++;
        }
    }
    McSessionProbe *probe = g_try_new0(McSessionProbe, 1);
    if (!probe) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate session probe");
        return NULL;
    }
    probe->argv = g_try_new0(gchar *, (gsize)count + 2U);
    if (!probe->argv) {
        g_free(probe);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Unable to allocate probe argument vector");
        return NULL;
    }
    probe->argv[0] = g_strdup(executable);
    for (guint i = 0; i < count; i++)
        probe->argv[i + 1U] = g_strdup(arguments[i]);
    for (guint i = 0; i <= count; i++) {
        if (!probe->argv[i]) {
            mc_session_probe_free(probe);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                                "Unable to copy probe argument");
            return NULL;
        }
    }
    return probe;
}

static void force_probe_exit(GCancellable *cancellable, gpointer data)
{
    (void)cancellable;
    g_subprocess_force_exit(G_SUBPROCESS(data));
}

static gboolean read_exact(GInputStream *stream, guint8 *buffer, gsize length,
                           GCancellable *cancellable, GError **error)
{
    gsize bytes_read = 0;
    if (!g_input_stream_read_all(stream, buffer, length, &bytes_read,
                                 cancellable, error))
        return FALSE;
    if (bytes_read != length) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Probe exited before completing its response");
        return FALSE;
    }
    return TRUE;
}

GVariant *mc_session_probe_query(GCancellable *cancellable,
    gpointer user_data, GError **error)
{
    McSessionProbe *probe = user_data;
    if (!probe || !probe->argv ||
        (cancellable && g_cancellable_set_error_if_cancelled(cancellable,
                                                             error)))
        return NULL;
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(
        G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
    GSubprocess *process = g_subprocess_launcher_spawnv(launcher,
        (const gchar * const *)probe->argv, error);
    g_object_unref(launcher);
    if (!process) return NULL;
    gulong cancel_handler = cancellable
        ? g_cancellable_connect(cancellable, G_CALLBACK(force_probe_exit),
                                g_object_ref(process), g_object_unref)
        : 0U;
    GInputStream *stdout_stream = g_subprocess_get_stdout_pipe(process);
    guint32 frame_length_le = 0U;
    gboolean ok = read_exact(stdout_stream, (guint8 *)&frame_length_le,
                              sizeof(frame_length_le), cancellable, error);
    guint32 frame_length = GUINT32_FROM_LE(frame_length_le);
    guint8 *buffer = NULL;
    if (ok && (frame_length == 0U ||
               frame_length > MC_TOPOLOGY_MAX_RESPONSE_BYTES)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Probe response length is outside API bounds");
        ok = FALSE;
    }
    if (ok) {
        buffer = g_try_malloc(frame_length);
        if (!buffer) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                                "Unable to allocate probe response buffer");
            ok = FALSE;
        }
    }
    if (ok)
        ok = read_exact(stdout_stream, buffer, frame_length, cancellable,
                        error);
    guint8 trailing = 0U;
    if (ok) {
        gssize extra = g_input_stream_read(stdout_stream, &trailing, 1U,
                                           cancellable, error);
        if (extra < 0) ok = FALSE;
        else if (extra != 0) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Probe response contains trailing data");
            ok = FALSE;
        }
    }
    if (!ok) g_subprocess_force_exit(process);
    GError *wait_error = NULL;
    gboolean exited_ok = g_subprocess_wait_check(process, cancellable,
                                                  &wait_error);
    if (!exited_ok) {
        g_subprocess_force_exit(process);
        g_subprocess_wait(process, NULL, NULL);
        if (ok) {
            g_propagate_error(error, wait_error);
            wait_error = NULL;
            ok = FALSE;
        }
    }
    g_clear_error(&wait_error);
    if (cancel_handler) g_cancellable_disconnect(cancellable, cancel_handler);
    GVariant *result = NULL;
    if (ok) {
        GBytes *bytes = g_bytes_new_take(buffer, frame_length);
        buffer = NULL;
        result = g_variant_ref_sink(g_variant_new_from_bytes(
            G_VARIANT_TYPE("a{sv}"), bytes, FALSE));
        g_bytes_unref(bytes);
        if (!g_variant_is_normal_form(result) ||
            g_variant_get_size(result) != frame_length) {
            g_clear_pointer(&result, g_variant_unref);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Probe returned malformed variant data");
        }
    }
    g_free(buffer);
    g_object_unref(process);
    return result;
}

void mc_session_probe_free(gpointer data)
{
    McSessionProbe *probe = data;
    if (!probe) return;
    g_strfreev(probe->argv);
    g_free(probe);
}
