#include "tr_host_internal.h"

#include <stdio.h>

/* How TailRemote is shared on the tailnet: HTTPS through Tailscale's web proxy, or, without
 * certificates, a private TCP route to a listener of its own. Only the starting thread, the
 * reaper thread and tr_host_stop (after it joined the reaper) call these, one at a time. */

static bool ensure_tenant_listener(tr_host_t *host, char *err, size_t err_cap) {
    if (host->tenant_http) return true;
    host->tenant_http = tr_host_start_tenant_listener(host, TR_TENANT_LOCAL_PORT);
    if (host->tenant_http) return true;
    snprintf(err, err_cap, "TailRemote could not open local port %u.", (unsigned)TR_TENANT_LOCAL_PORT);
    return false;
}

void tr_host_stop_tenant_listener(tr_host_t *host) {
    if (!host->tenant_http) return;
    tailhttp_stop(host->tenant_http);
    tailhttp_destroy(host->tenant_http);
    host->tenant_http = NULL;
}

bool tr_host_is_published_as(const tr_host_t *host, tr_tailnet_scheme_t scheme) {
    return host->serve_started && host->serve_scheme == scheme;
}

int tr_host_publish(tr_host_t *host, tr_tailnet_scheme_t scheme, char *err, size_t err_cap) {
    uint16_t local_port = tailhttp_port(host->http);
    if (scheme == TR_SCHEME_HTTP) {
        if (!ensure_tenant_listener(host, err, err_cap)) return -1;
        if (host->cfg.no_serve) return 0;
        /* Own the attempt from here on, so that quitting also cleans up after a failed one.
         * Removing a tenant route never touches another application's route. */
        pthread_mutex_lock(&host->mu);
        host->serve_scheme = TR_SCHEME_HTTP;
        host->serve_owned = true;
        pthread_mutex_unlock(&host->mu);
        if (tr_tailscale_tenant_start(host->cfg.https_port, local_port, err, err_cap) != 0) {
            /* No route may lead to the port once nothing of ours listens on it. */
            (void)tr_tailscale_tenant_stop(host->cfg.https_port);
            tr_host_stop_tenant_listener(host);
            return -1;
        }
        return 0;
    } else {
        if (!host->cfg.no_serve &&
            tr_tailscale_serve_start(local_port, host->cfg.https_port, err, err_cap) != 0) {
            return -1;
        }
        tr_host_stop_tenant_listener(host);
        if (host->cfg.no_serve) return 0;
    }
    pthread_mutex_lock(&host->mu);
    host->serve_scheme = scheme;
    pthread_mutex_unlock(&host->mu);
    return 0;
}

void tr_host_unpublish(tr_host_t *host) {
    if (host->serve_scheme == TR_SCHEME_HTTP) {
        (void)tr_tailscale_tenant_stop(host->cfg.https_port);
    } else {
        (void)tr_tailscale_serve_stop(host->cfg.https_port);
    }
}

void tr_host_note_missing_address(tr_ts_status_t *ts) {
    if (!ts->running || ts->url[0] || ts->error[0]) return;
    snprintf(ts->error, sizeof(ts->error), "%s",
             ts->scheme == TR_SCHEME_HTTP ? "Tailscale address unavailable."
                                          : "Tailscale MagicDNS URL unavailable");
}
