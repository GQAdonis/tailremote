#pragma once

#include "tr_tailnet_tenant.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TR_TS_MAX_PEERS 64
#define TR_TS_DEFAULT_HTTPS_PORT 7443

typedef struct {
    char id[128];
    char hostname[128];
    char dns[256];
    char os[32];
    char ipv4[64];
    char ipv6[64];
    char cur_addr[128];
    char relay[64];
    char last_seen[64];
    int64_t last_seen_epoch;
    bool online;
} tr_ts_peer_t;

typedef struct {
    bool available;
    bool running;
    char backend_state[64];
    char hostname[128];
    char dns[256];          /* MagicDNS name without trailing dot */
    char ipv4[64];          /* Primary Tailscale IPv4 (100.x.y.z) */
    char ipv6[64];          /* Primary Tailscale IPv6 (fd7a:...) */
    tr_tailnet_scheme_t scheme;
    char authority[280];    /* "<dns>:7443", or "<ipv4>:7443" on a tailnet without certificates */
    char url[300];          /* "https://<dns>:7443", or "http://<ipv4>:7443" */
    char error[256];
    tr_ts_peer_t peers[TR_TS_MAX_PEERS];
    size_t peer_count;
} tr_ts_status_t;

bool tr_tailscale_is_installed(void);

/* Query `tailscale status --json` and populate *out. Returns 0 if running, -1 otherwise. */
int tr_tailscale_query(tr_ts_status_t *out, uint16_t https_port);

int64_t tr_parse_rfc3339_utc(const char *s);

/* Address of TailRemote on a peer, using the scheme of this tailnet; empty if it has none. */
void tr_tailscale_peer_url(const tr_ts_status_t *st, const tr_ts_peer_t *peer, uint16_t port,
                           char *out, size_t cap);

/* Expose http://127.0.0.1:<local_port> on https://<magicdns>:<https_port> via `tailscale serve`.
 * Removes TailRemote's own tenant route from that port first. */
int tr_tailscale_serve_start(uint16_t local_port, uint16_t https_port, char *err_out, size_t err_cap);

/* Tear down `tailscale serve` for <https_port>. */
int tr_tailscale_serve_stop(uint16_t https_port);
bool tr_tailscale_serve_is_active(uint16_t https_port);

/* Forward tailnet port <public_port> to the tenant listener, for a tailnet without certificates.
 * Leaves other applications' routes alone and reports them. <https_local_port> identifies
 * TailRemote's own HTTPS route, which this one replaces. */
int tr_tailscale_tenant_start(uint16_t public_port, uint16_t https_local_port,
                              char *err_out, size_t err_cap);

/* Remove the tenant route if TailRemote owns it. */
int tr_tailscale_tenant_stop(uint16_t public_port);
bool tr_tailscale_tenant_is_active(uint16_t public_port);

/* Look up peer network path ("direct" or "relay:<region>") for an IPv4/IPv6 peer IP. */
bool tr_tailscale_peer_network_path(const tr_ts_status_t *st, const char *peer_ip,
                                    char *out, size_t out_cap);

/* Collect local IPv4 addresses (non-loopback) for Direct Network fallback. Returns count written. */
size_t tr_tailscale_local_ipv4s(char out[][64], size_t max_out);

/* Sanitize a hostname into a Tailscale DNS label (RFC 1035). Returns length written. */
size_t tr_tailscale_sanitize_hostname(const char *hostname, char *out, size_t out_cap);

/* Resolve a peer's display name using OS hostname and Tailscale DNSName. Returns length written. */
size_t tr_tailscale_resolve_peer_name(const char *host_name, const char *dns_name,
                                      const char *ts_host_name, char *out, size_t out_cap);

#ifdef __cplusplus
}
#endif
