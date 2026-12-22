#include "tr_tailnet_tenant.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { TR_PROXY_FIELD_COUNT = 6 };

static bool ends_with(const char *s, const char *suffix) {
    size_t len = strlen(s);
    size_t slen = strlen(suffix);
    return len >= slen && strcasecmp(s + len - slen, suffix) == 0;
}

tr_tailnet_scheme_t tr_tailnet_choose_scheme(const char *magic_dns_suffix, bool has_certificates) {
    /* The added dot makes "ts.net" itself match, but not "evilts.net". */
    char dotted[258];
    snprintf(dotted, sizeof(dotted), ".%s", magic_dns_suffix ? magic_dns_suffix : "");
    size_t len = strlen(dotted);
    while (len > 1 && dotted[len - 1] == '.') dotted[--len] = '\0';
    if (has_certificates || len <= 1 || ends_with(dotted, ".ts.net") ||
        ends_with(dotted, ".beta.tailscale.net")) {
        return TR_SCHEME_HTTPS;
    }
    return TR_SCHEME_HTTP;
}

/* Read an address and write its usual spelling, so that equal addresses compare equal. */
static bool parse_address(int family, const char *text, uint8_t bytes[16], char *canonical, size_t cap) {
    if (!text || inet_pton(family, text, bytes) != 1 ||
        !inet_ntop(family, bytes, canonical, (socklen_t)cap)) {
        return false;
    }
    /* One IPv4 address has one spelling, so forms such as 0100.64.0.1 are refused. */
    return family != AF_INET || strcmp(canonical, text) == 0;
}

bool tr_tailnet_is_address(const char *ip) {
    static const uint8_t kPrefix6[6] = {0xfd, 0x7a, 0x11, 0x5c, 0xa1, 0xe0};
    uint8_t bytes[16];
    char canonical[INET6_ADDRSTRLEN];
    if (parse_address(AF_INET, ip, bytes, canonical, sizeof(canonical))) {
        return bytes[0] == 100 && (bytes[1] & 0xC0) == 64;
    }
    return parse_address(AF_INET6, ip, bytes, canonical, sizeof(canonical)) &&
           memcmp(bytes, kPrefix6, sizeof(kPrefix6)) == 0;
}

void tr_tailnet_format_url(tr_tailnet_scheme_t scheme, const char *host, uint16_t port,
                           char *out, size_t cap) {
    const char *prefix = scheme == TR_SCHEME_HTTP ? "http" : "https";
    uint16_t default_port = scheme == TR_SCHEME_HTTP ? 80 : 443;
    if (port == default_port) {
        snprintf(out, cap, "%s://%s", prefix, host);
    } else {
        snprintf(out, cap, "%s://%s:%u", prefix, host, (unsigned)port);
    }
}

bool tr_tailnet_url_host(const char *ipv4, const char *ipv6, char *out, size_t cap) {
    if (tr_tailnet_is_address(ipv4)) {
        snprintf(out, cap, "%s", ipv4);
        return true;
    }
    if (tr_tailnet_is_address(ipv6)) {
        snprintf(out, cap, "[%s]", ipv6);
        return true;
    }
    if (cap > 0) out[0] = '\0';
    return false;
}

/* Decimal 0-65535 without a sign, spaces or leading zeros. */
static bool is_port(const char *text) {
    size_t len = strlen(text);
    if (len == 0 || len > 5 || (len > 1 && text[0] == '0')) return false;
    if (strspn(text, "0123456789") != len) return false;
    return strtol(text, NULL, 10) <= 65535;
}

static bool is_device_name(const char *host) {
    if (!host[0]) return false;
    for (const char *p = host; *p; ++p) {
        if (!(isalnum((unsigned char)*p) || *p == '.' || *p == '-')) return false;
    }
    return true;
}

static bool is_url_address(char *host) {
    size_t len = strlen(host);
    bool bracketed = len > 2 && host[0] == '[' && host[len - 1] == ']';
    if (bracketed) {
        host[len - 1] = '\0';
        host++;
    }
    return bracketed == (strchr(host, ':') != NULL) && tr_tailnet_is_address(host);
}

bool tr_tailnet_is_peer_url(const char *url) {
    if (!url) return false;
    bool secure = strncmp(url, "https://", 8) == 0;
    if (!secure && strncmp(url, "http://", 7) != 0) return false;

    char host[300];
    int n = snprintf(host, sizeof(host), "%s", url + (secure ? 8 : 7));
    if (n <= 0 || (size_t)n >= sizeof(host)) return false;
    char *colon = strrchr(host, ':');
    if (!colon || !is_port(colon + 1)) return false;
    *colon = '\0';
    return secure ? is_device_name(host) : is_url_address(host);
}

/* Split at single spaces. Exactly TR_PROXY_FIELD_COUNT fields must result. */
static bool split_proxy_fields(char *line, char *fields[TR_PROXY_FIELD_COUNT]) {
    for (int i = 0; i < TR_PROXY_FIELD_COUNT; ++i) {
        fields[i] = line;
        char *space = strchr(line, ' ');
        bool is_last = (i + 1 == TR_PROXY_FIELD_COUNT);
        if (is_last != (space == NULL)) return false;
        if (space) {
            *space = '\0';
            line = space + 1;
        }
    }
    return true;
}

bool tr_tailnet_parse_proxy_line(const char *line, char *client_ip, size_t cap) {
    char copy[108];
    char *fields[TR_PROXY_FIELD_COUNT];
    if (!line || !client_ip || cap == 0) return false;
    int n = snprintf(copy, sizeof(copy), "%s", line);
    if (n <= 0 || (size_t)n >= sizeof(copy) || !split_proxy_fields(copy, fields)) return false;

    bool is_v4 = strcmp(fields[1], "TCP4") == 0;
    if (strcmp(fields[0], "PROXY") != 0 || (!is_v4 && strcmp(fields[1], "TCP6") != 0)) return false;

    int family = is_v4 ? AF_INET : AF_INET6;
    uint8_t bytes[16];
    char source[INET6_ADDRSTRLEN];
    char destination[INET6_ADDRSTRLEN];
    if (!parse_address(family, fields[2], bytes, source, sizeof(source)) ||
        !parse_address(family, fields[3], bytes, destination, sizeof(destination)) ||
        !is_port(fields[4]) || !is_port(fields[5])) {
        return false;
    }
    n = snprintf(client_ip, cap, "%s", source);
    return n > 0 && (size_t)n < cap;
}

static bool is_loopback_target(const char *target, const char *prefix, uint16_t port) {
    char expected[64];
    snprintf(expected, sizeof(expected), "%s127.0.0.1:%u", prefix, (unsigned)port);
    if (strcmp(target, expected) == 0) return true;
    snprintf(expected, sizeof(expected), "%slocalhost:%u", prefix, (unsigned)port);
    return strcmp(target, expected) == 0;
}

static bool leads_to_tenant_port(const tr_jv_t *route) {
    return is_loopback_target(tr_jv_str(tr_jv_get(route, "TCPForward"), ""), "", TR_TENANT_LOCAL_PORT);
}

static bool is_own_tcp_route(const tr_jv_t *route) {
    return tr_jv_is_obj(route) && !tr_jv_str(tr_jv_get(route, "TerminateTLS"), "")[0] &&
           leads_to_tenant_port(route);
}

/* TailRemote's HTTPS route has one handler, which proxies everything to the main listener. */
static bool is_own_web_entry(const tr_jv_t *entry, uint16_t https_local_port) {
    const tr_jv_t *handlers = tr_jv_get(entry, "Handlers");
    if (!tr_jv_is_obj(handlers) || handlers->u.obj.count != 1) return false;
    const tr_jv_t *root = tr_jv_get(handlers, "/");
    if (!tr_jv_is_obj(root) || tr_jv_get(root, "Path") || tr_jv_get(root, "Text")) return false;
    return is_loopback_target(tr_jv_str(tr_jv_get(root, "Proxy"), ""), "http://", https_local_port);
}

static bool is_funnel_open(const tr_jv_t *config, const char *port_suffix) {
    const tr_jv_t *funnel = tr_jv_get(config, "AllowFunnel");
    if (!tr_jv_is_obj(funnel)) return false;
    for (size_t i = 0; i < funnel->u.obj.count; ++i) {
        const tr_jv_pair_t *pair = &funnel->u.obj.pairs[i];
        if (ends_with(pair->key, port_suffix) && tr_jv_bool(pair->val, false)) return true;
    }
    return false;
}

static void scan_web_entries(const tr_jv_t *config, const char *port_suffix, uint16_t https_local_port,
                             bool *has_own, bool *has_foreign) {
    const tr_jv_t *web = tr_jv_get(config, "Web");
    *has_own = false;
    *has_foreign = false;
    if (!tr_jv_is_obj(web)) return;
    for (size_t i = 0; i < web->u.obj.count; ++i) {
        const tr_jv_pair_t *pair = &web->u.obj.pairs[i];
        if (!ends_with(pair->key, port_suffix)) continue;
        if (is_own_web_entry(pair->val, https_local_port)) *has_own = true;
        else *has_foreign = true;
    }
}

/* Another route to the tenant listener may lack the PROXY setting, and its clients could then
 * invent an address. */
static bool is_private_port_exposed(const tr_jv_t *config, const char *public_port_key) {
    const tr_jv_t *tcp = tr_jv_get(config, "TCP");
    if (!tr_jv_is_obj(tcp)) return false;
    for (size_t i = 0; i < tcp->u.obj.count; ++i) {
        const tr_jv_pair_t *pair = &tcp->u.obj.pairs[i];
        if (strcmp(pair->key, public_port_key) != 0 && leads_to_tenant_port(pair->val)) return true;
    }
    return false;
}

tr_tenant_route_t tr_tenant_route_evaluate(const tr_jv_t *config, uint16_t public_port,
                                           uint16_t https_local_port) {
    char port_suffix[8];
    snprintf(port_suffix, sizeof(port_suffix), ":%u", (unsigned)public_port);
    const char *port_key = port_suffix + 1;

    bool has_own_web = false;
    bool has_foreign_web = false;
    if (is_funnel_open(config, port_suffix)) return TR_TENANT_ROUTE_PUBLIC_FUNNEL;
    scan_web_entries(config, port_suffix, https_local_port, &has_own_web, &has_foreign_web);
    if (has_foreign_web) return TR_TENANT_ROUTE_CONFLICT;
    if (is_private_port_exposed(config, port_key)) return TR_TENANT_ROUTE_EXPOSED_PRIVATE_PORT;

    const tr_jv_t *route = tr_jv_get(tr_jv_get(config, "TCP"), port_key);
    if (!route) return TR_TENANT_ROUTE_MISSING;
    if (is_own_tcp_route(route)) {
        return tr_jv_i64(tr_jv_get(route, "ProxyProtocol"), 0) == 1 ? TR_TENANT_ROUTE_READY
                                                                  : TR_TENANT_ROUTE_REPLACE_TCP;
    }
    bool is_own_https = has_own_web && tr_jv_bool(tr_jv_get(route, "HTTPS"), false);
    return is_own_https ? TR_TENANT_ROUTE_REPLACE_HTTPS : TR_TENANT_ROUTE_CONFLICT;
}

bool tr_tenant_route_is_own(const tr_jv_t *config, uint16_t public_port) {
    char key[8];
    snprintf(key, sizeof(key), "%u", (unsigned)public_port);
    return is_own_tcp_route(tr_jv_get(tr_jv_get(config, "TCP"), key));
}

bool tr_tenant_route_problem(tr_tenant_route_t state, uint16_t public_port, char *out, size_t cap) {
    switch (state) {
    case TR_TENANT_ROUTE_PUBLIC_FUNNEL:
        snprintf(out, cap, "Port %u has public Funnel access enabled", (unsigned)public_port);
        return true;
    case TR_TENANT_ROUTE_CONFLICT:
        snprintf(out, cap, "Tailscale port %u already serves a different application.",
                 (unsigned)public_port);
        return true;
    case TR_TENANT_ROUTE_EXPOSED_PRIVATE_PORT:
        snprintf(out, cap, "Another Tailscale route leads to TailRemote's private port %u. "
                           "Remove that route.", (unsigned)TR_TENANT_LOCAL_PORT);
        return true;
    case TR_TENANT_ROUTE_READY:
    case TR_TENANT_ROUTE_MISSING:
    case TR_TENANT_ROUTE_REPLACE_TCP:
    case TR_TENANT_ROUTE_REPLACE_HTTPS:
        break;
    }
    return false;
}

bool tr_tenant_is_unknown_proxy_flag(const char *output) {
    return output && strstr(output, "not defined") && strstr(output, "proxy-protocol");
}
