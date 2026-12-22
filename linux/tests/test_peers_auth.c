#include "host/tr_host_internal.h"
#include "host/tr_tailscale_proxy_peer.h"
#include "tr_json.h"
#include "tr_settings.h"
#include "wol/tr_wol.h"

#undef NDEBUG
#include <arpa/inet.h>
#include <assert.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static bool g_trusted_proxy = true;

bool tr_tailscale_is_trusted_loopback_proxy(const char *peer_ip, uint16_t peer_port,
                                            uint16_t server_port) {
    (void)peer_ip;
    (void)peer_port;
    (void)server_port;
    return g_trusted_proxy;
}

/* Minimal stubs for non-/api/peers host symbols referenced by tr_host_http.c */
uint64_t tr_host_now_ms(void) { return 1000; }
int tr_host_generate_direct_token(char *out, size_t cap) {
    snprintf(out, cap, "A3K9M7");
    return 0;
}
bool tr_host_direct_token_matches(const char *candidate, const char *expected) {
    return candidate && expected && strcmp(candidate, expected) == 0;
}
void tr_host_refresh_idle_inhibit_locked(tr_host_t *host) { (void)host; }
void tr_host_sync_sleep_inhibit(tr_host_t *host) { (void)host; }
void tr_host_sync_direct_mdns(tr_host_t *host) { (void)host; }
bool tr_host_detach_session_locked(tr_host_t *host, tr_session_t *s) { (void)host; (void)s; return false; }
void tr_host_wake_reaper(tr_host_t *host) { (void)host; }
bool tr_host_update_idle_state_locked(tr_host_t *host) { (void)host; return false; }
void tr_host_teardown_session_resources(tr_session_t *s) { (void)s; }
void tr_host_handle_status(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d) {
    (void)h; (void)r; (void)d;
    tailhttp_send_json(c, 200, "{}", 2, NULL);
}
void tr_host_handle_update_install(tr_host_t *h, tailhttp_conn_t *c) {
    (void)h;
    tailhttp_send_error(c, 409, "No update.", NULL, false);
}
void tr_host_handle_index_html(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r,
                               bool d, bool i, const char *e) {
    (void)h; (void)r; (void)d; (void)i; (void)e;
    tailhttp_send_bytes(c, 200, "text/html", "", 0, NULL);
}
void tr_host_handle_device(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d) {
    (void)h; (void)r; (void)d;
    tailhttp_send_json(c, 200, "{}", 2, NULL);
}
void tr_host_handle_wake(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d, bool l) {
    (void)h; (void)r; (void)d; (void)l;
    tailhttp_send_json(c, 200, "{}", 2, NULL);
}
void tr_host_handle_offer(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d, uint64_t g) {
    (void)h; (void)r; (void)d; (void)g;
    tailhttp_send_error(c, 400, "stub", NULL, false);
}
void tr_host_handle_control_state(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d) {
    (void)h; (void)r; (void)d;
    tailhttp_send_json(c, 200, "{}", 2, NULL);
}
void tr_host_handle_session_routes(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d) {
    (void)h; (void)r; (void)d;
    tailhttp_send_error(c, 404, "stub", NULL, false);
}
void tr_host_handle_displays(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r) {
    (void)h; (void)r;
    tailhttp_send_error(c, 404, "stub", NULL, false);
}
void tr_host_handle_drop_target(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r) {
    (void)h; (void)r;
    tailhttp_send_error(c, 404, "stub", NULL, false);
}
void tr_host_handle_clipboard(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r) {
    (void)h; (void)r;
    tailhttp_send_error(c, 404, "stub", NULL, false);
}
void tr_host_handle_upload(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r) {
    (void)h; (void)r;
    tailhttp_send_error(c, 404, "stub", NULL, false);
}

typedef struct {
    int status;
    char body[4096];
} http_reply_t;

static http_reply_t send_http(uint16_t port, const char *raw_req) {
    http_reply_t rep;
    memset(&rep, 0, sizeof(rep));

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    assert(inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr) == 1);
    assert(connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0);

    size_t len = strlen(raw_req);
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, raw_req + off, len - off);
        assert(n > 0);
        off += (size_t)n;
    }

    char buf[8192];
    size_t total = 0;
    while (total + 1 < sizeof(buf)) {
        ssize_t n = read(fd, buf + total, sizeof(buf) - 1 - total);
        if (n <= 0) break;
        total += (size_t)n;
    }
    buf[total] = '\0';
    close(fd);

    char *sp = strchr(buf, ' ');
    if (sp) rep.status = atoi(sp + 1);
    char *sep = strstr(buf, "\r\n\r\n");
    if (sep) {
        snprintf(rep.body, sizeof(rep.body), "%s", sep + 4);
    }
    return rep;
}

static void assert_peer_row_json(const char *body) {
    tr_jv_t *arr = tr_json_parse(body, strlen(body));
    assert(tr_jv_is_arr(arr));
    assert(tr_jv_len(arr) == 1);
    const tr_jv_t *row = tr_jv_at(arr, 0);
    assert(tr_jv_is_obj(row));
    assert(strcmp(tr_jv_str(tr_jv_get(row, "id"), ""), "peer-1") == 0);
    assert(strcmp(tr_jv_str(tr_jv_get(row, "name"), ""), "Studio") == 0);
    assert(strcmp(tr_jv_str(tr_jv_get(row, "dns"), ""), "studio.ts.net") == 0);
    assert(strcmp(tr_jv_str(tr_jv_get(row, "os"), ""), "macOS") == 0);
    assert(strcmp(tr_jv_str(tr_jv_get(row, "url"), ""), "https://studio.ts.net:7443") == 0);
    assert(strcmp(tr_jv_str(tr_jv_get(row, "deviceType"), ""), "desktop") == 0);
    assert(tr_jv_bool(tr_jv_get(row, "available"), true) == false);
    assert(tr_jv_bool(tr_jv_get(row, "canWake"), false) == true);
    assert(tr_jv_bool(tr_jv_get(row, "viewing"), true) == false);
    tr_json_free(arr);
}

#define TENANT_LINE "PROXY TCP4 100.64.0.99 100.64.0.2 51234 17582\r\n"

static int send_tenant(tr_host_t *host, const char *proxy_line, const char *method, const char *path,
                       const char *headers) {
    char req[1024];
    snprintf(req, sizeof(req), "%s%s %s HTTP/1.1\r\n%sConnection: close\r\n\r\n",
             proxy_line, method, path, headers);
    return send_http(tailhttp_port(host->tenant_http), req).status;
}

/* On a tailnet without certificates, only Tailscale's PROXY line says who the viewer is. */
static void check_tenant_listener(tr_host_t *host) {
    const char *good = "Host: 100.64.0.2:7443\r\n";
    tr_ts_status_t saved = host->ts;
    host->ts.scheme = TR_SCHEME_HTTP;
    snprintf(host->ts.authority, sizeof(host->ts.authority), "100.64.0.2:7443");
    snprintf(host->ts.url, sizeof(host->ts.url), "http://100.64.0.2:7443");
    host->tenant_http = tr_host_start_tenant_listener(host, 0);
    assert(host->tenant_http != NULL);

    assert(send_tenant(host, TENANT_LINE, "GET", "/api/device", good) == 200);

    /* Closed without an answer: no line, a malformed or endless one, or not from Tailscale */
    char endless[200];
    memset(endless, 'A', sizeof(endless) - 1);
    endless[sizeof(endless) - 1] = '\0';
    assert(send_tenant(host, "", "GET", "/api/device", good) == 0);
    assert(send_tenant(host, "PROXY UNKNOWN\r\n", "GET", "/api/device", good) == 0);
    assert(send_tenant(host, "PROXY TCP4 100.64.0.99 100.64.0.2 1 2\n", "GET", "/api/device", good) == 0);
    assert(send_tenant(host, endless, "GET", "/api/device", good) == 0);
    g_trusted_proxy = false;
    assert(send_tenant(host, TENANT_LINE, "GET", "/api/device", good) == 0);
    g_trusted_proxy = true;

    /* Refused: a source outside the tailnet, whatever the client claims, and another host name */
    assert(send_tenant(host, "PROXY TCP4 192.168.1.5 100.64.0.2 1 2\r\n", "GET", "/api/device",
                       "Host: 100.64.0.2:7443\r\nX-Forwarded-For: 100.64.0.99\r\n") == 403);
    assert(send_tenant(host, TENANT_LINE, "GET", "/api/device", "Host: evil.example.com\r\n") == 403);
    assert(send_tenant(host, TENANT_LINE, "GET", "/api/device",
                       "Host: 100.64.0.2:7443\r\nTailscale-Funnel-Request: ?1\r\n") == 403);

    /* Actions need the shared address as origin; a missing origin is not enough */
    assert(send_tenant(host, TENANT_LINE, "POST", "/api/control-state",
                       "Host: 100.64.0.2:7443\r\nOrigin: http://100.64.0.2:7443\r\n") == 200);
    assert(send_tenant(host, TENANT_LINE, "POST", "/api/control-state", good) == 403);
    assert(send_tenant(host, TENANT_LINE, "POST", "/api/control-state",
                       "Host: 100.64.0.2:7443\r\nOrigin: https://100.64.0.2:7443\r\n") == 403);

    /* Never local, even with the local key */
    char local[256];
    snprintf(local, sizeof(local), "Host: 100.64.0.2:7443\r\nOrigin: http://100.64.0.2:7443\r\n"
             "X-TailRemote-Local: %s\r\n", host->local_key);
    assert(send_tenant(host, TENANT_LINE, "POST", "/api/direct", local) == 403);

    /* The caller address comes from the line and ignores forwarding headers */
    tailhttp_header_t xff = { .name = "X-Forwarded-For", .value = "100.64.0.7" };
    tailhttp_req_t req;
    memset(&req, 0, sizeof(req));
    snprintf(req.peer_ip, sizeof(req.peer_ip), "127.0.0.1");
    snprintf(req.proxied_ip, sizeof(req.proxied_ip), "100.64.0.99");
    req.headers[0] = xff;
    req.header_count = 1;
    char caller[64];
    tr_host_get_caller_ip(host, &req, false, caller, sizeof(caller));
    assert(strcmp(caller, "100.64.0.99") == 0);

    /* The main listener serves only HTTPS names, so it refuses the tenant address */
    assert(send_http(tailhttp_port(host->http),
                     "GET /api/device HTTP/1.1\r\nHost: 100.64.0.2:7443\r\n"
                     "X-Forwarded-For: 100.64.0.99\r\nConnection: close\r\n\r\n").status == 403);

    tailhttp_stop(host->tenant_http);
    tailhttp_destroy(host->tenant_http);
    host->tenant_http = NULL;
    host->ts = saved;
}

int main(void) {
    char tmpl[] = "/tmp/tr-peers-auth-XXXXXX";
    char *dir = mkdtemp(tmpl);
    assert(dir != NULL);
    char settings_path[512];
    snprintf(settings_path, sizeof(settings_path), "%s/settings.json", dir);
    assert(setenv("TAILREMOTE_SETTINGS_PATH", settings_path, 1) == 0);

    tr_wol_cached_peer_t cached;
    memset(&cached, 0, sizeof(cached));
    snprintf(cached.id, sizeof(cached.id), "peer-1");
    snprintf(cached.dns, sizeof(cached.dns), "studio.ts.net");
    snprintf(cached.name, sizeof(cached.name), "Studio");
    snprintf(cached.host_name, sizeof(cached.host_name), "Studio");
    snprintf(cached.device_type, sizeof(cached.device_type), "desktop");
    cached.lan_count = 1;
    snprintf(cached.lans[0].mac, sizeof(cached.lans[0].mac), "aa:bb:cc:dd:ee:ff");
    snprintf(cached.lans[0].broadcast, sizeof(cached.lans[0].broadcast), "192.168.1.255");
    snprintf(cached.lans[0].subnet, sizeof(cached.lans[0].subnet), "192.168.1.0/24");
    assert(tr_wol_cache_merge_and_save(&cached, 1));

    tr_host_t *host = (tr_host_t *)calloc(1, sizeof(*host));
    assert(host != NULL);
    pthread_mutex_init(&host->mu, NULL);
    pthread_mutex_init(&host->direct_ctrl_mu, NULL);
    snprintf(host->local_key, sizeof(host->local_key),
             "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    snprintf(host->direct_token, sizeof(host->direct_token), "A3K9M7");
    host->ts.running = true;
    snprintf(host->ts.url, sizeof(host->ts.url), "https://linux.ts.net:7443");
    host->ts.peer_count = 1;
    snprintf(host->ts.peers[0].id, sizeof(host->ts.peers[0].id), "peer-1");
    snprintf(host->ts.peers[0].hostname, sizeof(host->ts.peers[0].hostname), "Studio");
    snprintf(host->ts.peers[0].dns, sizeof(host->ts.peers[0].dns), "studio.ts.net");
    snprintf(host->ts.peers[0].os, sizeof(host->ts.peers[0].os), "macOS");
    host->ts.peers[0].online = false;

    assert(tr_host_start_http(host) == 0);
    uint16_t main_port = tailhttp_port(host->http);
    assert(main_port > 0);

    host->direct_http = tr_host_start_direct_listener(host, 0);
    assert(host->direct_http != NULL);
    uint16_t direct_port = tailhttp_port(host->direct_http);
    assert(direct_port > 0);

    char req[1024];

    /* 1. Local panel request -> 200 */
    snprintf(req, sizeof(req),
             "GET /api/peers HTTP/1.1\r\n"
             "Host: 127.0.0.1:%u\r\n"
             "X-TailRemote-Local: %s\r\n"
             "Connection: close\r\n\r\n",
             (unsigned)main_port, host->local_key);
    http_reply_t r = send_http(main_port, req);
    assert(r.status == 200);
    assert_peer_row_json(r.body);

    /* 2. Tailscale-authenticated remote request -> 200 */
    snprintf(req, sizeof(req),
             "GET /api/peers HTTP/1.1\r\n"
             "Host: linux.ts.net:7443\r\n"
             "X-Forwarded-For: 100.64.0.99\r\n"
             "Connection: close\r\n\r\n");
    r = send_http(main_port, req);
    assert(r.status == 200);
    assert_peer_row_json(r.body);

    /* 3. Direct Network authenticated remote request -> 403 */
    snprintf(req, sizeof(req),
             "GET /api/peers HTTP/1.1\r\n"
             "Host: 127.0.0.1:%u\r\n"
             "Cookie: tr_auth=%s\r\n"
             "Connection: close\r\n\r\n",
             (unsigned)direct_port, host->direct_token);
    r = send_http(direct_port, req);
    assert(r.status == 403);

    /* 4. Direct Network unauthenticated remote request -> 401 */
    snprintf(req, sizeof(req),
             "GET /api/peers HTTP/1.1\r\n"
             "Host: 127.0.0.1:%u\r\n"
             "Connection: close\r\n\r\n",
             (unsigned)direct_port);
    r = send_http(direct_port, req);
    assert(r.status == 401);

    /* 5. Unauthenticated / untrusted remote requests on main listener -> 403 */
    snprintf(req, sizeof(req),
             "GET /api/peers HTTP/1.1\r\n"
             "Host: linux.ts.net:7443\r\n"
             "Connection: close\r\n\r\n");
    assert(send_http(main_port, req).status == 403);

    snprintf(req, sizeof(req),
             "GET /api/peers HTTP/1.1\r\n"
             "Host: other.ts.net:7443\r\n"
             "X-Forwarded-For: 100.64.0.99\r\n"
             "Connection: close\r\n\r\n");
    assert(send_http(main_port, req).status == 403);

    snprintf(req, sizeof(req),
             "GET /api/peers HTTP/1.1\r\n"
             "Host: linux.ts.net:7443\r\n"
             "X-Forwarded-For: 192.168.1.50\r\n"
             "Connection: close\r\n\r\n");
    assert(send_http(main_port, req).status == 403);

    snprintf(req, sizeof(req),
             "GET /api/peers HTTP/1.1\r\n"
             "Host: linux.ts.net:7443\r\n"
             "X-Forwarded-For: 100.64.0.99\r\n"
             "Tailscale-Funnel-Request: ?1\r\n"
             "Connection: close\r\n\r\n");
    assert(send_http(main_port, req).status == 403);

    g_trusted_proxy = false;
    snprintf(req, sizeof(req),
             "GET /api/peers HTTP/1.1\r\n"
             "Host: linux.ts.net:7443\r\n"
             "X-Forwarded-For: 100.64.0.99\r\n"
             "Connection: close\r\n\r\n");
    assert(send_http(main_port, req).status == 403);
    g_trusted_proxy = true;

    /* 6. Local-only admin route remains 403 for Tailscale remote viewer */
    snprintf(req, sizeof(req),
             "POST /api/direct HTTP/1.1\r\n"
             "Host: linux.ts.net:7443\r\n"
             "X-Forwarded-For: 100.64.0.99\r\n"
             "Origin: https://linux.ts.net:7443\r\n"
             "Content-Type: application/json\r\n"
             "Content-Length: 17\r\n"
             "Connection: close\r\n\r\n"
             "{\"enabled\":false}");
    assert(send_http(main_port, req).status == 403);

    /* 7. Tenant listener on a tailnet without certificates */
    check_tenant_listener(host);

    tailhttp_stop(host->direct_http);
    tailhttp_destroy(host->direct_http);
    tailhttp_stop(host->http);
    tailhttp_destroy(host->http);
    pthread_mutex_destroy(&host->direct_ctrl_mu);
    pthread_mutex_destroy(&host->mu);
    free(host);

    char wol_path[512];
    snprintf(wol_path, sizeof(wol_path), "%s/wol-cache.json", dir);
    (void)unlink(wol_path);
    (void)unlink(settings_path);
    (void)rmdir(dir);
    unsetenv("TAILREMOTE_SETTINGS_PATH");

    printf("test_peers_auth: PASS\n");
    return 0;
}
