## Context

See `.kbd-orchestrator/phases/headscale-tenant-integration/assessment.md` for evidence and the routes compared. In short: the three hosts assume `https://<MagicDNS name>:7443`; the deployed tenant has MagicDNS but no certificates.

## Goals / Non-Goals

**Goals:** work on the deployed tenant without changing it; leave `.ts.net` tailnets alone; add no library.

**Non-Goals:** cluster changes, login-server selection, cross-tenant views.

## Decisions

**1. Decide the scheme once, from `tailscale status --json`.**

| Tailnet suffix | Certificates offered | Result |
|---|---|---|
| any | yes | HTTPS |
| ends in `.ts.net` or `.beta.tailscale.net` | no | current behaviour, unchanged |
| anything else | no | HTTP |

The suffix is `CurrentTailnet.MagicDNSSuffix`. Match on a dot boundary. If it is missing, treat the tailnet as Tailscale's own, so HTTP is never chosen by accident. Certificates are a server-wide setting in Headscale, so peers are assumed to use the same scheme as this device.

*Alternative:* always fall back to HTTP. Rejected because it would silently weaken Tailscale users who only forgot to enable certificates.

**2. Use a Tailscale Serve TCP route with the PROXY protocol.** The route is `tailscale serve --tcp=7443 --proxy-protocol=1 tcp://127.0.0.1:<tenant port>`. An HTTP Serve route answers only to names, so it cannot serve a number address. Over TCP, Tailscale adds one line at the start of each connection stating the viewer's tailnet address, which replaces `X-Forwarded-For`.

The route goes to a separate loopback listener used only on these tailnets, so the existing HTTPS path is untouched. On that listener the host:

- accepts a connection only from the Tailscale process, using the check each host already has;
- requires a valid PROXY line, within a short time and size limit, before reading any HTTP;
- requires the stated source to be a tailnet address, and ignores any `X-Forwarded-For` the viewer sends;
- never treats a request as local.

If the installed Tailscale does not support `--proxy-protocol`, the host asks the user to update Tailscale and does not publish without it.

*Alternatives:* an HTTP route by name (failed on a real device, see decision 3); listening directly on the tailnet address (no loopback protection, needs firewall handling, and fails where Tailscale has no network interface); Direct mode (listens on all interfaces and relies on a 6-character code).

**3. Share the tailnet number address.** Tested on 2026-12-21 between two Macs on the `test` tenant:

| Address | Second Mac |
|---|---|
| `http://macbookpro:7443` | name does not resolve |
| `http://macbookpro.test.ts.prometheusags.ai:7443` | resolves; SSL error in an incognito Chrome window, consistent with the HTTPS-only rule |
| `http://100.64.0.2:7443` | works in normal and incognito Chrome |

The likely reason the one-word name fails is that macOS does not apply the search domain Tailscale supplies, so it resolves only where the local network supplies one. The host shares its IPv4 tailnet address, or the bracketed IPv6 address if it has no IPv4. It accepts only that authority on port 7443 and checks `Origin` against it. Panels show the device name beside the address. The address is read again whenever Tailscale status changes.

*Alternative:* remove `includeSubDomains` from the website and use full names. Rejected: it changes an unrelated site, and browsers keep the rule until they revisit it or it expires.

**4. Replace only our own route.** Tailscale refuses to change a port between TCP and HTTPS in place, so the host turns its old route off first, then adds the new one. A route counts as ours only if it forwards to TailRemote's loopback port. TCP routes are stored by port, not device name, so a rename needs no cleanup. If the new route fails after the old one is removed, the host reports it and retries. A route that belongs to another app, or is public, is left alone. macOS and Windows already check this; Linux does not, so the check is new there and applies only on tailnets using HTTP. The same gap on Tailscale tailnets is reported separately, not changed here.

**5. Peer requests use number addresses on HTTP tailnets.** They come from `TailscaleIPs` in the status. macOS may block plain HTTP from apps to these addresses; if testing shows it does, add an exception limited to the tailnet ranges and never allow arbitrary HTTP loads. The peer list and wake cache keep the device's DNS name in its own field instead of taking it from the address.

## Risks / Trade-offs

- The viewer cannot verify the host over HTTP, so an imposter page is possible if the viewer's Tailscale is off → accepted by the owner on 2026-12-21; documented in `SECURITY.md` with the advice to keep Tailscale connected on the viewer; certificates later remove it. Ordinary DNS rebinding from another site is blocked, because the host checks the address in every request.
- Number addresses are hard to recognise, and a bookmark could reach a different device if a removed device's address is reused → show the device name in the panel and on the viewer page.
- Phones and Windows or Linux viewers have not been tried → check before release (task 6).
- Reading the PROXY line is new code in three hosts at a security boundary → strict parser, tests for malformed and missing lines, and a security review.
- No clipboard API or keyboard lock → documented; certificates later remove the limit.
- All devices in a tenant can control each other's hosts → state it in `SECURITY.md`.
- Older hosts on the same tenant are not listed → expected, since they cannot publish there today.

## Migration Plan

Nothing to migrate. Rolling back means installing the previous version and running `tailscale serve --tcp=7443 off`.

## Open Questions

- Should Headscale certificates follow as a separate change in the fork?
