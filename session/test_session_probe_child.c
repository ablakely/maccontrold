#include <glib.h>

#include <errno.h>
#include <string.h>
#include <unistd.h>

static gboolean write_all(const guint8 *data, gsize length)
{
    while (length > 0U) {
        ssize_t written = write(STDOUT_FILENO, data, length);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return FALSE;
        data += (gsize)written;
        length -= (gsize)written;
    }
    return TRUE;
}

static gboolean write_variant(GVariant *value, gboolean trailing)
{
    GBytes *bytes = g_variant_get_data_as_bytes(value);
    gsize length = 0;
    const guint8 *data = g_bytes_get_data(bytes, &length);
    guint32 frame = GUINT32_TO_LE((guint32)length);
    gboolean ok = write_all((const guint8 *)&frame, sizeof(frame)) &&
                  write_all(data, length);
    if (ok && trailing) {
        const guint8 extra = 0xa5U;
        ok = write_all(&extra, 1U);
    }
    g_bytes_unref(bytes);
    return ok;
}

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    if (g_str_equal(argv[1], "hang")) {
        sleep(10U);
        return 0;
    }
    if (g_str_equal(argv[1], "failure")) return 7;
    if (g_str_equal(argv[1], "oversized")) {
        guint32 length = GUINT32_TO_LE(1024U * 1024U + 1U);
        return write_all((const guint8 *)&length, sizeof(length)) ? 0 : 8;
    }
    if (g_str_equal(argv[1], "truncated")) {
        const guint8 response[] = {8U, 0U, 0U, 0U, 0x01U, 0x02U};
        return write_all(response, sizeof(response)) ? 0 : 8;
    }
    if (g_str_equal(argv[1], "malformed")) {
        const guint8 response[] = {1U, 0U, 0U, 0U, 0xffU};
        return write_all(response, sizeof(response)) ? 0 : 8;
    }
    if (g_str_equal(argv[1], "trailing")) {
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&builder, "{sv}", "probe",
                              g_variant_new_string("ok"));
        GVariant *result = g_variant_ref_sink(g_variant_builder_end(&builder));
        gboolean ok = write_variant(result, TRUE);
        g_variant_unref(result);
        return ok ? 0 : 8;
    }
    if (!g_str_equal(argv[1], "valid")) return 2;
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&builder, "{sv}", "probe",
                          g_variant_new_string("ok"));
    GVariant *result = g_variant_ref_sink(g_variant_builder_end(&builder));
    gboolean ok = write_variant(result, FALSE);
    g_variant_unref(result);
    return ok ? 0 : 8;
}
