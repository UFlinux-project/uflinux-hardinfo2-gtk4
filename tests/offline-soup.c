// SPDX-License-Identifier: GPL-2.0-or-later
/* Test-only libsoup 3 interposer. Check every outgoing message, serve the
 * installed fixtures locally and simulate a rejected comparison database. */
#include <libsoup/soup.h>

GInputStream *soup_session_send(SoupSession *session, SoupMessage *msg,
                                GCancellable *cancel, GError **error)
{
    GUri *uri = soup_message_get_uri(msg);
    g_autofree char *url = g_uri_to_string(uri);
    g_assert_cmpstr(soup_message_get_method(msg), ==, "GET");
    g_assert_cmpint(soup_message_headers_get_content_length(soup_message_get_request_headers(msg)), ==, 0);
    g_assert_true(g_regex_match_simple(
        "^https://api\\.hardinfo2\\.org/((?!benchmark)[a-z_-]+\\.(ids|json)|"
        "benchmark\\.json\\?ver=[0-9.]+&L=[0-9]+&rel=[0-9]+)$", url, 0, 0));
    g_printerr("offline GET %s\n", url);

    const char *name = g_uri_get_path(uri) + 1;
    if (g_str_equal(name, "benchmark.json"))
        return g_memory_input_stream_new_from_data("{\"CPU Fibonacci\":false}", -1, NULL);
    if (g_str_equal(name, "cpuflags.json"))
        return g_memory_input_stream_new_from_data("{}", -1, NULL);
    g_autoptr(GFile) file = g_file_new_build_filename("/usr/share/hardinfo2", name, NULL);
    return G_INPUT_STREAM(g_file_read(file, cancel, error));
}

SoupStatus soup_message_get_status(SoupMessage *msg)
{
    return SOUP_STATUS_OK;
}
