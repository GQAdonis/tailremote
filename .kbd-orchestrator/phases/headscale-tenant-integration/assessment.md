# ASSESSMENT: headscale-tenant-integration

Project: TailRemote
Date: 2026-12-21
Codebase baseline: `main` at `f35f252` (v2.4.0), no source changes in this phase
Cross-tool progress: none

Evidence labels: **observed** (read live or run), **code** (read in source, not run), **inferred** (follows from code or docs, not tested).

## User outcome

A person whose computers are joined to a tenant of the deployed Headscale installation opens TailRemote's address in a browser on another device of that tenant and controls the first computer, as they can on a Tailscale tailnet.

## The deployment today

- **observed** One tenant, `test`, Ready, at `https://test.prometheusags.ai`; MagicDNS suffix `test.ts.prometheusags.ai`; addresses 100.64.0.0/22 and fd7a:115c:a1e0:1::/64; relay `derp.prometheusags.ai`.
- **observed** This Mac is joined as `macbookpro` (100.64.0.2). No other device is visible in the tenant.
- **observed** The tenant gives nodes no HTTPS certificate: `CertDomains` is null, and its rendered config has no `dns.certificates` section.
- **code** The fork can issue them (`hscontrol/noise.go` SetDNSHandler, `hscontrol/dns/`), and that code is in `66e13ee3`, the last commit the deploy workflow ran on successfully. The running image was not matched to that commit.

## Implementation status

| Area | Status | Finding |
|---|---|---|
| Media (WebRTC) on tenant addresses | PARTIAL | **code** The tenant's ranges fall inside the ranges `tailrtc` accepts. Not run between two devices. |
| macOS host, Tailscale mode | MISSING | **code + observed** `TSAccess.validateStatus` stops when `CertDomains` is empty, which it is here. |
| Windows host, Tailscale mode | MISSING | **code** `configureServeWith` (`windows/host/Tailnet.h`) fails for the same reason. |
| Linux host, Tailscale mode | MISSING | **code** Runs `tailscale serve --https=7443` without checking for certificates. **inferred** The command fails, because Headscale answers its feature check with "not implemented", and the host falls back to a loopback address. |
| Peer list and reverse-control check | MISSING | **code** All three hosts build `https://<name>:7443` for peers. |
| Error guidance | MISSING | **code** macOS and Windows send the user to the Tailscale admin console, which does not manage this tailnet. |
| Direct (LAN / VPN) mode over the tenant | PARTIAL | **code** The README already suggests it for Headscale. It should work by IP address with a 6-character code, but it is off by default when Tailscale is installed, listens on every network interface, and has no peer list. Not run. |

## Routes compared

| | A. HTTP Serve inside the tailnet | B. Certificates from Headscale | C. Direct mode only |
|---|---|---|---|
| Cluster or DNS change | None | Yes, see below | None |
| TailRemote change | Moderate, three hosts | None needed for access | Guidance only |
| Encryption between devices | WireGuard, when the name resolves to the tailnet address | WireGuard and TLS | WireGuard when used by tailnet IP |
| Who is allowed | Tailnet membership, as today | Tailnet membership, as today | Anyone with the code who can reach the port, including on the LAN |
| Peer list | Yes | Yes | No |
| Browser clipboard API and keyboard lock | Not available on plain HTTP | Available | Not available on plain HTTP |

**Route B needs, at minimum:**
1. A DNS provider the fork supports (acme-dns, Cloudflare, Gigahost, Hetzner, PowerDNS or RFC 2136). The zone is at GoDaddy (**observed** nameservers), which is not one of them, so `ts.prometheusags.ai` would have to be delegated.
2. A change to the fork's operator, which does not render `dns.certificates` (**code**).
3. A provider credential in each tenant namespace.
4. A wider tenant egress policy: today it allows only Postgres and cluster DNS (**observed**).
5. A redeploy, which restarts every unpinned tenant.

**Recommendation: A now, with B as a later upgrade.** A is the only route that uses the installation as it is and keeps tailnet identity and the peer list. If B is done later, the same hosts should move to HTTPS by themselves.

## Risks in route A

- **No proof of which host answered.** HTTPS certificates let the browser check the host's identity. With `http://macbookpro:7443`, a viewer whose Tailscale is off, or whose local network answers for that name, could open an imposter page that captures what they type. This needs the owner's explicit acceptance.
- **HSTS.** **observed** `https://prometheusags.ai` sends `Strict-Transport-Security: max-age=31536000; includeSubDomains`. A browser that has visited that site will turn `http://macbookpro.test.ts.prometheusags.ai:7443` into HTTPS and fail. The one-word name `http://macbookpro:7443` is not covered by that rule, and **code** Tailscale's Serve accepts it. It relies on the viewer using the tailnet's DNS search domain. **inferred**, needs a real check on each viewer platform.
- **IP addresses do not work with HTTP Serve.** **code** Serve matches on host name, so `http://100.64.0.2:7443` finds no handler.
- **macOS blocks plain HTTP to full names in apps.** No exception was found in the repo. One-word names should be allowed by default, so the macOS peer list has to use them. **inferred**
- **Linux can overwrite another app's route.** **code** The Linux host does not read the existing Serve configuration before using port 7443. This already applies on Tailscale tailnets.
- **Tenant policy is allow-all.** **observed + docs** Every device in a tenant could control every TailRemote host in it, and the operator has no per-tenant policy setting yet.
- **IPv6 between devices** timed out in the fork's own testing. IPv4 is the path to rely on.

## Spec gaps

`openspec/specs/` is empty, so no accepted behaviour exists for tailnet access. The proposal adds it as `tailnet-access`.

## Build health and constraints

- Build and tests: UNKNOWN for this phase; none were run.
- Known constraint violations: none introduced, since no source changed.
- Test coverage: existing serve and status tests cover `ts.net` names only.

## Goal progress

- Hosts and viewers work on the deployed tenant: NOT MET
- Tailscale tailnets unchanged: MET so far (no change made)
- Native host sub-megabyte: MET so far (no change made)
- Assessment and proposal only, no cluster change: MET

## Adopted-outcome inputs (proposed, awaiting the owner)

- Operation: open and control a host from another device in the same tenant.
- Baseline: blocked on macOS and Windows by the certificate check; Linux UNKNOWN in practice.
- Environments: macOS, Windows and Linux hosts; desktop and mobile browsers joined to the tenant.
- Safety checks: no public Funnel, tailnet peers only, same-origin checks kept.
- Excluded: cluster changes, login-server selection inside TailRemote, cross-tenant operator view, Tailscale SaaS behaviour changes.
- Risks to accept: the viewer cannot verify the host's identity; no browser clipboard API or keyboard lock on plain HTTP.
- Decision owner: the project owner.

## Review

Reviewed once by a separate agent reading the source. It ran nothing. Its findings are included above and in the proposal. The multi-model review in `/kbd-assess` was not run.

ASSESSMENT COMPLETE

## Real-device result (2026-12-21) — supersedes the one-word address above

The owner accepted the HTTP approach and its trade-offs, and joined a second Mac (`traviss-mac-mini`) to the `test` tenant.

- One-word name: did not resolve on the second Mac (observed). Neither Mac applies the search domain Tailscale supplies; the first Mac resolves such names probably because its router supplies one (inferred).
- Full name: resolved, but gave an SSL error in incognito Chrome (reported by the owner), consistent with the website's HTTPS-only rule. No request reached the page.
- Number address over a Tailscale Serve TCP route: worked in normal and incognito Chrome; the log shows the requests came from the second Mac's tailnet address, passed by the PROXY protocol.
- Traffic between the two Macs was relayed (about 50–70 ms), not direct. Not investigated.
- Not tried: phones, Windows, Linux, other browsers, and TailRemote itself.

The proposal now uses number addresses. The test page and its route were removed.
