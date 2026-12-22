Implementation starts only after the owner approves this proposal. Tests are written with the code and run once, at the end (section 6).

## 1. Check the riskiest assumption first

- [x] 1.1 Join a second device to the `test` tenant
- [x] 1.2 Serve a harmless test page and open it from the second device by one-word name (failed), full name (failed) and number address (worked); then remove the route
- [x] 1.3 Return to design decision 3 and replace the address (number address over a TCP route)

## 2. macOS host

- [x] 2.1 Read the tailnet suffix, choose the scheme and publish, recognise and replace the TCP route in `TSAccess.swift`
- [x] 2.2 Add the tenant listener and strict PROXY line reader in `TailHTTP.swift` and `Server.swift`, reusing `TailscaleProxyPeer.swift`
- [x] 2.3 Check the address and origin per request in `Server.swift`
- [x] 2.4 Use number addresses in `PeerDiscovery.swift` and wake requests; keep the DNS name separately in `WakeOnLAN.swift`; advertise HTTP addresses in `DirectNetworkBonjour.swift`
- [x] 2.5 Tests for each row of the scheme table, valid, malformed, oversized, slow and missing PROXY lines, a non-Tailscale process, a forged `X-Forwarded-For`, wrong host, foreign origins, route conflicts, address change, old Tailscale and a failed switch

## 3. Windows host

- [x] 3.1 The same scheme choice and route handling in `Tailnet.cpp` and `Tailnet.h`
- [x] 3.2 Tenant listener and PROXY line reader in `TailHTTP.cpp`; address and origin checks in `HostAuth.cpp`; addresses and forced TLS in `Host.cpp`, `HostRoutes.cpp`, `Peer.cpp` and `WakeOnLAN.cpp`; the command-line status and the panel's `Model.h` and `PanelActions.cpp`
- [x] 3.3 Tests matching 2.5

## 4. Linux host

- [x] 4.1 Read suffix and certificates, choose the scheme and handle the route in `tr_tailscale.c` and `tr_host.c`; on HTTP tailnets, read the existing Serve configuration and refuse conflicts and Funnel (new on Linux)
- [x] 4.2 Tenant listener and PROXY line reader in `tailhttp/`; address and origin checks in `tr_host_http.c`; peer addresses in `tr_host_peers.c`, `tr_host_offer.c`, `panel/tr_panel_peers.c` and `wol/tr_wol_relay.c`
- [x] 4.3 Tests matching 2.5

## 5. What users see

- [ ] 5.1 Tenant-appropriate messages in the macOS, Windows and Linux panels, in every supported language; show the device name beside the number address
- [x] 5.2 Update `README.md`, `SECURITY.md` and `SKILL.md`: joining a tenant, HTTP inside the tailnet and its missing host verification, the clipboard and shortcut limits, and who can connect

## 6. Verify once, when everything above is complete

- [ ] 6.1 Build all three hosts, run their tests and check package sizes
- [ ] 6.2 Run the tenant scenarios on real devices, including a phone
- [ ] 6.3 Run the `.ts.net` scenarios on a Tailscale tailnet
- [x] 6.4 Record anything not exercised, including the move to HTTPS if no tenant has certificates
- [x] 6.5 Independent security review of the tenant listener and PROXY line reader

## 7. Results so far (2026-12-22)

Tasks 6.1 to 6.3 stay open until the Windows and Linux hosts have run on real computers.

Worked on real devices, with the macOS host:

- Headscale tenant without certificates: controlled from a second Mac, and from an iPhone over Wi-Fi and over cellular
- Tailscale tailnet with certificates: controlled from an iPhone at the usual `https://<name>:7443` address
- Tailscale tailnet before certificates were enabled: nothing was published, over HTTP or HTTPS
- Moving the running host from the tenant to the Tailscale tailnet and back: it changed address by itself, and closed the tenant listener once the HTTPS address was up

Checked by automated tests only:

- Windows host: built and tested in CI; the installer is 539,136 bytes
- Linux host: built and tested in an Ubuntu 24.04 amd64 container; the stripped program is 523,736 bytes

Not exercised:

- Windows and Linux hosts on a real computer, and their panels on screen
- The Linux packages and the ARM64 Linux build
- A tenant that gains certificates
- Tailscale's userspace networking mode, where a tailnet device may be able to reach port 17582 directly and claim another device's address (raised in review, not confirmed)
