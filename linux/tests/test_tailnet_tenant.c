/* Rules for tailnets without certificates: addresses, routes and what is asked of Tailscale. */
#include "tr_tailscale.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern int tr_tailscale_query_with_bin(const char *ts_bin, tr_ts_status_t *out, uint16_t https_port);
extern int tr_tailscale_tenant_start_with_bin(const char *ts_bin, uint16_t public_port,
                                              uint16_t https_local_port, char *err_out, size_t err_cap);
extern int tr_tailscale_tenant_stop_with_bin(const char *ts_bin, uint16_t public_port);

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            exit(1);                                                            \
        }                                                                       \
    } while (0)

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static const char kOwnRoute[] =
    "{\"TCP\":{\"7443\":{\"TCPForward\":\"127.0.0.1:17582\",\"ProxyProtocol\":1}}}";
static const char kOwnRouteWithoutProxy[] =
    "{\"TCP\":{\"7443\":{\"TCPForward\":\"127.0.0.1:17582\"}}}";
static const char kOwnHttpsRoute[] =
    "{\"TCP\":{\"7443\":{\"HTTPS\":true}},\"Web\":{\"pc.test.example.com:7443\":"
    "{\"Handlers\":{\"/\":{\"Proxy\":\"http://127.0.0.1:7442\"}}}}}";
static const char kForeignRoute[] = "{\"TCP\":{\"7443\":{\"TCPForward\":\"127.0.0.1:22\"}}}";
static const char kPublish[] = "serve --bg --tcp=7443 --proxy-protocol=1 tcp://127.0.0.1:17582\n";

static char g_dir[] = "/tmp/tr-tenant-test-XXXXXX";

static void path_in_dir(const char *name, char *out, size_t cap) {
    CHECK(snprintf(out, cap, "%s/%s", g_dir, name) < (int)cap);
}

static void write_file(const char *name, const char *text) {
    char path[256];
    path_in_dir(name, path, sizeof(path));
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    CHECK(fputs(text, f) != EOF && fclose(f) == 0);
}

static void check_file(const char *name, const char *expected) {
    char path[256];
    char text[1024];
    path_in_dir(name, path, sizeof(path));
    FILE *f = fopen(path, "r");
    CHECK(f != NULL);
    text[fread(text, 1, sizeof(text) - 1, f)] = '\0';
    fclose(f);
    if (strcmp(text, expected) != 0) fprintf(stderr, "got: %s\nexpected: %s\n", text, expected);
    CHECK(strcmp(text, expected) == 0);
}

/* A Tailscale stand-in that remembers its Serve routes and logs the calls that change them. */
static const char *fake_tailscale(const char *current, const char *published, const char *publish_error) {
    static char bin[256];
    path_in_dir("tailscale", bin, sizeof(bin));
    write_file("tailscale",
               "#!/bin/sh\n"
               "d=$(dirname \"$0\")\n"
               "if [ \"$*\" = 'serve status --json' ]; then cat \"$d/current\"; exit 0; fi\n"
               "echo \"$*\" >> \"$d/calls\"\n"
               "case \"$*\" in\n"
               "*' off') echo '{}' > \"$d/current\" ;;\n"
               "*) if [ -s \"$d/error\" ]; then cat \"$d/error\" >&2; exit 1; fi\n"
               "   cp \"$d/published\" \"$d/current\" ;;\n"
               "esac\n");
    CHECK(chmod(bin, 0700) == 0);
    write_file("current", current);
    write_file("published", published);
    write_file("error", publish_error);
    write_file("calls", "");
    return bin;
}

static void test_scheme_table(void) {
    static const struct { const char *suffix; bool certificates; tr_tailnet_scheme_t expected; } rows[] = {
        {"test.example.com", true, TR_SCHEME_HTTPS},
        {"tail12345.ts.net", true, TR_SCHEME_HTTPS},
        {"tail12345.ts.net", false, TR_SCHEME_HTTPS},
        {"Tail12345.TS.NET.", false, TR_SCHEME_HTTPS},
        {"ts.net", false, TR_SCHEME_HTTPS},
        {"user.beta.tailscale.net", false, TR_SCHEME_HTTPS},
        {"", false, TR_SCHEME_HTTPS},
        {NULL, false, TR_SCHEME_HTTPS},
        {"test.example.com", false, TR_SCHEME_HTTP},
        {"test.example.com.", false, TR_SCHEME_HTTP},
        {"evilts.net", false, TR_SCHEME_HTTP},
        {"ts.net.example.com", false, TR_SCHEME_HTTP},
    };
    for (size_t i = 0; i < COUNT(rows); ++i) {
        CHECK(tr_tailnet_choose_scheme(rows[i].suffix, rows[i].certificates) == rows[i].expected);
    }
}

static void test_addresses(void) {
    static const char *const inside[] = {"100.64.0.0", "100.127.255.255", "fd7a:115c:a1e0::1",
                                         "fd7a:115c:a1e0:ffff::1"};
    static const char *const outside[] = {"100.63.255.255", "100.128.0.0", "127.0.0.1", "192.168.1.2",
                                          "0100.64.0.1", "100.64.1", "fd7a:115c:a1e1::1",
                                          "::ffff:100.64.0.1", "", "100.64.0.1 ", "pc.test.example.com"};
    for (size_t i = 0; i < COUNT(inside); ++i) CHECK(tr_tailnet_is_address(inside[i]));
    for (size_t i = 0; i < COUNT(outside); ++i) CHECK(!tr_tailnet_is_address(outside[i]));
    CHECK(!tr_tailnet_is_address(NULL));

    char host[80];
    CHECK(tr_tailnet_url_host("100.64.0.2", "fd7a:115c:a1e0::2", host, sizeof(host)));
    CHECK(strcmp(host, "100.64.0.2") == 0);
    CHECK(tr_tailnet_url_host("192.168.1.2", "fd7a:115c:a1e0::2", host, sizeof(host)));
    CHECK(strcmp(host, "[fd7a:115c:a1e0::2]") == 0);
    CHECK(!tr_tailnet_url_host("192.168.1.2", "", host, sizeof(host)) && !host[0]);
}

static void test_peer_urls(void) {
    static const char *const valid[] = {"https://mini.tail1.ts.net:7443", "http://100.64.0.1:7443",
                                        "http://[fd7a:115c:a1e0::1]:7443"};
    static const char *const invalid[] = {
        "", "http://mini.tail1.ts.net:7443", "http://192.168.1.2:7443", "https://mini", "https://:7443",
        "https://a/b:7443", "https://a\r\nX: y:7443", "https://mini:7443/x", "https://user@mini:7443",
        "http://fd7a:115c:a1e0::1:7443", "http://[100.64.0.1]:7443", "ftp://mini:7443"};
    for (size_t i = 0; i < COUNT(valid); ++i) CHECK(tr_tailnet_is_peer_url(valid[i]));
    for (size_t i = 0; i < COUNT(invalid); ++i) CHECK(!tr_tailnet_is_peer_url(invalid[i]));
    CHECK(!tr_tailnet_is_peer_url(NULL));
}

static void check_proxy_source(const char *line, const char *expected) {
    char ip[64];
    CHECK(tr_tailnet_parse_proxy_line(line, ip, sizeof(ip)) && strcmp(ip, expected) == 0);
}

static void test_proxy_line(void) {
    check_proxy_source("PROXY TCP4 100.64.0.1 100.64.0.2 51234 17582", "100.64.0.1");
    check_proxy_source("PROXY TCP6 fd7a:115c:a1e0::1 fd7a:115c:a1e0::2 51234 17582", "fd7a:115c:a1e0::1");
    check_proxy_source("PROXY TCP6 FD7A:115C:A1E0:0::1 fd7a:115c:a1e0::2 1 2", "fd7a:115c:a1e0::1");
    static const char *const refused[] = {
        "", "PROXY", "PROXY UNKNOWN", "PROXY UNKNOWN 100.64.0.1 100.64.0.2 1 2", "GET / HTTP/1.1",
        "proxy TCP4 100.64.0.1 100.64.0.2 1 2", "PROXY TCP4 fd7a:115c:a1e0::1 100.64.0.2 1 2",
        "PROXY TCP6 100.64.0.1 100.64.0.2 1 2", "PROXY TCP4 100.64.0.1 nowhere 1 2",
        "PROXY TCP4 100.64.0.1 100.64.0.2 1", "PROXY TCP4 100.64.0.1 100.64.0.2 1 2 3",
        "PROXY  TCP4 100.64.0.1 100.64.0.2 1 2", "PROXY TCP4 100.64.0.1 100.64.0.2 1 2 ",
        "PROXY TCP4 100.64.0.1 100.64.0.2 65536 2", "PROXY TCP4 100.64.0.1 100.64.0.2 01 2",
        "PROXY TCP4 100.64.0.1 100.64.0.2 -1 2", "PROXY TCP4 100.64.0.1 100.64.0.2 1 \t2"};
    char ip[64];
    for (size_t i = 0; i < COUNT(refused); ++i) CHECK(!tr_tailnet_parse_proxy_line(refused[i], ip, sizeof(ip)));
}

static tr_tenant_route_t evaluate(const char *json) {
    tr_jv_t *config = tr_json_parse(json, strlen(json));
    CHECK(tr_jv_is_obj(config));
    tr_tenant_route_t state = tr_tenant_route_evaluate(config, 7443, 7442);
    tr_json_free(config);
    return state;
}

static void test_route_states(void) {
    static const struct { const char *json; tr_tenant_route_t expected; } rows[] = {
        {"{}", TR_TENANT_ROUTE_MISSING},
        {"{\"TCP\":{\"8443\":{\"HTTPS\":true}}}", TR_TENANT_ROUTE_MISSING},
        {kOwnRoute, TR_TENANT_ROUTE_READY},
        {kOwnRouteWithoutProxy, TR_TENANT_ROUTE_REPLACE_TCP},
        {"{\"TCP\":{\"7443\":{\"TCPForward\":\"localhost:17582\",\"ProxyProtocol\":2}}}",
         TR_TENANT_ROUTE_REPLACE_TCP},
        {kOwnHttpsRoute, TR_TENANT_ROUTE_REPLACE_HTTPS},
        {kForeignRoute, TR_TENANT_ROUTE_CONFLICT},
        {"{\"TCP\":{\"7443\":{\"TCPForward\":\"127.0.0.1:17582\",\"ProxyProtocol\":1,"
         "\"TerminateTLS\":\"pc\"}}}", TR_TENANT_ROUTE_CONFLICT},
        {"{\"TCP\":{\"7443\":{\"HTTPS\":true}},\"Web\":{\"pc:7443\":{\"Handlers\":{\"/\":"
         "{\"Proxy\":\"http://127.0.0.1:3000\"}}}}}", TR_TENANT_ROUTE_CONFLICT},
        {"{\"TCP\":{\"7443\":{\"TCPForward\":\"127.0.0.1:17582\",\"ProxyProtocol\":1},"
         "\"9000\":{\"TCPForward\":\"127.0.0.1:17582\"}}}", TR_TENANT_ROUTE_EXPOSED_PRIVATE_PORT},
        {"{\"TCP\":{\"7443\":{\"TCPForward\":\"127.0.0.1:17582\",\"ProxyProtocol\":1}},"
         "\"AllowFunnel\":{\"pc.test.example.com:7443\":true}}", TR_TENANT_ROUTE_PUBLIC_FUNNEL},
    };
    for (size_t i = 0; i < COUNT(rows); ++i) CHECK(evaluate(rows[i].json) == rows[i].expected);
}

static void check_start(const char *bin, int expected_rc, const char *expected_error, const char *calls) {
    char err[256] = {0};
    CHECK(tr_tailscale_tenant_start_with_bin(bin, 7443, 7442, err, sizeof(err)) == expected_rc);
    if (strcmp(err, expected_error) != 0) fprintf(stderr, "got error: %s\n", err);
    CHECK(strcmp(err, expected_error) == 0);
    check_file("calls", calls);
}

static void test_publishing(void) {
    const char *update = "Update Tailscale to use TailRemote on this network.";
    char calls[512];

    check_start(fake_tailscale("{}", kOwnRoute, ""), 0, "", kPublish);
    check_start(fake_tailscale(kOwnRoute, kOwnRoute, ""), 0, "", "");
    snprintf(calls, sizeof(calls), "serve --https=7443 off\n%s", kPublish);
    check_start(fake_tailscale(kOwnHttpsRoute, kOwnRoute, ""), 0, "", calls);
    snprintf(calls, sizeof(calls), "serve --tcp=7443 off\n%s", kPublish);
    check_start(fake_tailscale(kOwnRouteWithoutProxy, kOwnRoute, ""), 0, "", calls);
    check_start(fake_tailscale(kForeignRoute, kOwnRoute, ""), -1,
                "Tailscale port 7443 already serves a different application.", "");

    /* An old command-line tool refuses the option; an old service drops it silently. */
    check_start(fake_tailscale("{}", kOwnRoute, "flag provided but not defined: -proxy-protocol\n"),
                -1, update, kPublish);
    snprintf(calls, sizeof(calls), "%sserve --tcp=7443 off\n", kPublish);
    check_start(fake_tailscale("{}", kOwnRouteWithoutProxy, ""), -1, update, calls);

    /* Useful errors are shown, but Tailscale's admin console does not manage a tenant. */
    check_start(fake_tailscale("{}", kOwnRoute, "Access denied: serve config denied\n"), -1,
                "Access denied: serve config denied", kPublish);
    check_start(fake_tailscale("{}", kOwnRoute, "Visit https://login.tailscale.com/f/serve\n"), -1,
                "Tailscale did not publish TailRemote.", kPublish);
    check_start(fake_tailscale("not json", kOwnRoute, ""), -1,
                "Could not read Tailscale's Serve settings.", "");
}

static void test_removal(void) {
    CHECK(tr_tailscale_tenant_stop_with_bin(fake_tailscale(kOwnRoute, "", ""), 7443) == 0);
    check_file("calls", "serve --tcp=7443 off\n");
    CHECK(tr_tailscale_tenant_stop_with_bin(fake_tailscale(kForeignRoute, "", ""), 7443) == 0);
    check_file("calls", "");
    CHECK(tr_tailscale_tenant_stop_with_bin(fake_tailscale(kOwnHttpsRoute, "", ""), 7443) == 0);
    check_file("calls", "");
}

static void query_status(const char *suffix, const char *cert_domains, tr_ts_status_t *st) {
    char script[2048];
    char bin[256];
    snprintf(script, sizeof(script),
             "#!/bin/sh\ncat <<'EOF'\n"
             "{\"BackendState\":\"Running\",\"CurrentTailnet\":{\"MagicDNSSuffix\":\"%s\"},"
             "\"CertDomains\":%s,\"Self\":{\"HostName\":\"pc\",\"DNSName\":\"pc.%s.\","
             "\"TailscaleIPs\":[\"100.64.0.2\",\"fd7a:115c:a1e0::2\"]},"
             "\"Peer\":{\"k\":{\"ID\":\"p1\",\"HostName\":\"mini\",\"DNSName\":\"mini.%s.\","
             "\"OS\":\"macOS\",\"Online\":true,\"TailscaleIPs\":[\"100.64.0.1\"]}}}\nEOF\n",
             suffix, cert_domains, suffix, suffix);
    write_file("status", script);
    path_in_dir("status", bin, sizeof(bin));
    CHECK(chmod(bin, 0700) == 0);
    CHECK(tr_tailscale_query_with_bin(bin, st, 7443) == 0);
}

static void check_status(const char *suffix, const char *certs, const char *url, const char *peer_url) {
    tr_ts_status_t st;
    char actual[320];
    query_status(suffix, certs, &st);
    CHECK(strcmp(st.url, url) == 0);
    CHECK(strcmp(st.authority, strstr(url, "://") + 3) == 0);
    CHECK(st.peer_count == 1);
    tr_tailscale_peer_url(&st, &st.peers[0], 7443, actual, sizeof(actual));
    CHECK(strcmp(actual, peer_url) == 0);
}

static void test_status(void) {
    check_status("test.example.com", "null", "http://100.64.0.2:7443", "http://100.64.0.1:7443");
    check_status("test.example.com", "[\"pc.test.example.com\"]", "https://pc.test.example.com:7443",
                 "https://mini.test.example.com:7443");
    check_status("tail1.ts.net", "[]", "https://pc.tail1.ts.net:7443", "https://mini.tail1.ts.net:7443");
}

int main(void) {
    CHECK(mkdtemp(g_dir) != NULL);
    test_scheme_table();
    test_addresses();
    test_peer_urls();
    test_proxy_line();
    test_route_states();
    test_publishing();
    test_removal();
    test_status();

    static const char *const files[] = {"tailscale", "current", "published", "error", "calls", "status"};
    for (size_t i = 0; i < COUNT(files); ++i) {
        char path[256];
        path_in_dir(files[i], path, sizeof(path));
        (void)unlink(path);
    }
    (void)rmdir(g_dir);
    puts("test_tailnet_tenant: all checks passed");
    return 0;
}
