#include "xsettings.h"

#include <string.h>

static void append_u16(GByteArray *bytes, guint16 value, gboolean little)
{
    guint8 data[] = {0, 0};
    data[little ? 0 : 1] = (guint8)(value & 0xffU);
    data[little ? 1 : 0] = (guint8)(value >> 8);
    g_byte_array_append(bytes, data, sizeof(data));
}

static void append_u32(GByteArray *bytes, guint32 value, gboolean little)
{
    guint8 data[4];
    for (guint i = 0; i < 4; i++)
        data[little ? i : 3U - i] = (guint8)(value >> (i * 8U));
    g_byte_array_append(bytes, data, sizeof(data));
}

static void append_integer(GByteArray *bytes, const gchar *name,
                           gint32 value, gboolean little)
{
    gsize length = strlen(name);
    guint8 header[] = {0, 0};
    g_byte_array_append(bytes, header, sizeof(header));
    append_u16(bytes, (guint16)length, little);
    g_byte_array_append(bytes, (const guint8 *)name, (guint)length);
    while (bytes->len & 3U) {
        guint8 zero = 0;
        g_byte_array_append(bytes, &zero, 1);
    }
    append_u32(bytes, 1U, little); /* last-change serial */
    append_u32(bytes, (guint32)value, little);
}

static GByteArray *make_property(gboolean little, guint count)
{
    GByteArray *bytes = g_byte_array_new();
    guint8 header[] = {little ? 0U : 1U, 0, 0, 0};
    g_byte_array_append(bytes, header, sizeof(header));
    append_u32(bytes, 7U, little);
    append_u32(bytes, count, little);
    return bytes;
}

static void test_little_endian_settings(void)
{
    GByteArray *bytes = make_property(TRUE, 2);
    append_integer(bytes, "Gdk/WindowScalingFactor", 2, TRUE);
    append_integer(bytes, "Xft/DPI", 139264, TRUE);
    McXsettingsObservations result = {0};
    g_assert_true(mc_xsettings_parse(bytes->data, bytes->len, &result));
    g_assert_true(result.gtk_window_scale_available);
    g_assert_cmpuint(result.gtk_window_scale, ==, 2U);
    g_assert_true(result.xft_dpi_available);
    g_assert_cmpfloat_with_epsilon(result.xft_dpi, 136.0, 0.001);
    g_byte_array_unref(bytes);
}

static void test_big_endian_settings(void)
{
    GByteArray *bytes = make_property(FALSE, 1);
    append_integer(bytes, "Gdk/WindowScalingFactor", 1, FALSE);
    McXsettingsObservations result = {0};
    g_assert_true(mc_xsettings_parse(bytes->data, bytes->len, &result));
    g_assert_cmpuint(result.gtk_window_scale, ==, 1U);
    g_assert_false(result.xft_dpi_available);
    g_byte_array_unref(bytes);
}

static void test_unavailable_dpi_and_no_settings(void)
{
    GByteArray *bytes = make_property(TRUE, 1);
    append_integer(bytes, "Xft/DPI", -1, TRUE);
    McXsettingsObservations result = {0};
    g_assert_true(mc_xsettings_parse(bytes->data, bytes->len, &result));
    g_assert_false(result.xft_dpi_available);
    g_byte_array_unref(bytes);

    bytes = make_property(TRUE, 0);
    g_assert_true(mc_xsettings_parse(bytes->data, bytes->len, &result));
    g_assert_false(result.gtk_window_scale_available);
    g_byte_array_unref(bytes);
}

static void test_reject_malformed_records(void)
{
    McXsettingsObservations result = {0};
    GByteArray *bytes = make_property(TRUE, 1);
    append_integer(bytes, "Gdk/WindowScalingFactor", 9, TRUE);
    g_assert_false(mc_xsettings_parse(bytes->data, bytes->len, &result));
    g_byte_array_unref(bytes);

    bytes = make_property(TRUE, 1);
    append_integer(bytes, "Xft/DPI", 0, TRUE);
    g_assert_false(mc_xsettings_parse(bytes->data, bytes->len, &result));
    g_byte_array_unref(bytes);

    bytes = make_property(TRUE, 2);
    append_integer(bytes, "Gdk/WindowScalingFactor", 2, TRUE);
    append_integer(bytes, "Gdk/WindowScalingFactor", 2, TRUE);
    g_assert_false(mc_xsettings_parse(bytes->data, bytes->len, &result));
    g_byte_array_unref(bytes);

    bytes = make_property(TRUE, 1);
    append_integer(bytes, "Gdk/WindowScalingFactor", 2, TRUE);
    g_byte_array_set_size(bytes, bytes->len - 1U);
    g_assert_false(mc_xsettings_parse(bytes->data, bytes->len, &result));
    g_byte_array_unref(bytes);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/xsettings/little-endian", test_little_endian_settings);
    g_test_add_func("/xsettings/big-endian", test_big_endian_settings);
    g_test_add_func("/xsettings/unavailable", test_unavailable_dpi_and_no_settings);
    g_test_add_func("/xsettings/malformed", test_reject_malformed_records);
    return g_test_run();
}
