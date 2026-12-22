#pragma once

/* Rules for tailnets that offer no HTTPS certificates, such as a Headscale tenant. */

#include "tr_json.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Loopback port that only Tailscale's private TCP route may reach. */
#define TR_TENANT_LOCAL_PORT 17582

typedef enum {
    TR_SCHEME_HTTPS = 0,
    TR_SCHEME_HTTP,
} tr_tailnet_scheme_t;

typedef enum {
    TR_TENANT_ROUTE_READY = 0,
    TR_TENANT_ROUTE_MISSING,
    TR_TENANT_ROUTE_REPLACE_TCP,
    TR_TENANT_ROUTE_REPLACE_HTTPS,
    TR_TENANT_ROUTE_PUBLIC_FUNNEL,
    TR_TENANT_ROUTE_CONFLICT,
    TR_TENANT_ROUTE_EXPOSED_PRIVATE_PORT,
} tr_tenant_route_t;

/* HTTP only when the tailnet is not Tailscale's own and offers no certificates. */
tr_tailnet_scheme_t tr_tailnet_choose_scheme(const char *magic_dns_suffix, bool has_certificates);

bool tr_tailnet_is_address(const char *ip);

/* Write "http(s)://<host>[:<port>]", leaving out a scheme's default port. */
void tr_tailnet_format_url(tr_tailnet_scheme_t scheme, const char *host, uint16_t port,
                           char *out, size_t cap);

/* URL form of a device's tailnet address; IPv6 is bracketed and used only without IPv4. */
bool tr_tailnet_url_host(const char *ipv4, const char *ipv6, char *out, size_t cap);

/* True for "https://<name>:<port>" or "http://<tailnet address>:<port>" and nothing else. */
bool tr_tailnet_is_peer_url(const char *url);

/* Read the source address from a PROXY protocol v1 line without its CRLF. */
bool tr_tailnet_parse_proxy_line(const char *line, char *client_ip, size_t cap);

/* Judge a Serve configuration; https_local_port is where TailRemote's own HTTPS route leads. */
tr_tenant_route_t tr_tenant_route_evaluate(const tr_jv_t *config, uint16_t public_port,
                                           uint16_t https_local_port);

/* True if public_port leads to the tenant listener, with or without the PROXY setting. */
bool tr_tenant_route_is_own(const tr_jv_t *config, uint16_t public_port);

/* Describe a state only the user can resolve. Returns false for the other states. */
bool tr_tenant_route_problem(tr_tenant_route_t state, uint16_t public_port, char *out, size_t cap);

/* True if a command's output says it does not know --proxy-protocol. */
bool tr_tenant_is_unknown_proxy_flag(const char *output);

#ifdef __cplusplus
}
#endif
