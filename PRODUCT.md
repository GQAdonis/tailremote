# Product

<!-- impeccable:product-schema 1 -->

## Platform

web

## Users

Confirmed by the owner on 2026-12-21; all four are in scope, with no ranking given yet.

- Individuals reaching their own Mac, PC or Linux machine from a browser, tablet or phone on their own tailnet.
- Tenants of the owner's multi-tenant Headscale service, each reaching machines inside their own isolated tailnet.
- Operators and support staff reaching machines across several tenants.
- AI agents that install the host and view or control a remote screen as part of automated work.

## Product Purpose

TailRemote is a native remote desktop host for macOS, Windows and Linux (Wayland) that streams the screen to any browser over peer-to-peer WebRTC. This version must work on a Tailscale tailnet or on the owner's multi-tenant Headscale fork.

## Positioning

Open decision. The upstream claim is "the fastest remote desktop" in a roughly 0.5 MB native host. How this version is positioned for Headscale tenants and operators has not been decided.

## Operating Context

- Tailscale mode: signalling over Tailscale Serve HTTPS, media over WebRTC inside the tailnet.
- Direct (LAN / other VPN) mode for networks without Tailscale.
- The owner's Headscale fork (`GQAdonis/headscale`) runs one isolated headscale instance per tenant on Kubernetes, each with its own hostname, behind a shared gateway and a shared DERP relay.
- A `tailremote` CLI with plain-text output is used by people and by AI agents.

## Capabilities and Constraints

- Browser viewer in `web/`; native host panels in `macos/Sources/TailRemote/UI`, `windows/panel` and `linux/src/panel`.
- **Binding constraint: the native host stays sub-megabyte.**
- Not confirmed as binding (the owner did not select them): the zero-framework / no-bundled-runtime rule, the no-relay P2P-only rule, and keeping the TailRemote name and branding.
- Undecided: how a host or viewer selects a Headscale tenant's login server, and what an operator's cross-tenant view looks like.

## Evidence on Hand

- `README.md` benchmarks and size history, `docs/DEVELOPMENT.md`, `SECURITY.md`, `SKILL.md` (agent install guide).
- Headscale fork documentation in `docs/multi-tenancy/` of that repository, including its stated limitations.
- No user research, testimonials or pricing exist in this repository; do not invent any.

## Product Principles

Open decision. None have been confirmed beyond the size constraint above.
