---
type: SessionRecord
id: karpathy-session-17d31b3b5254988e
title: Karpathy session 17d31b3b5254
tags:
- karpathy
- session-learning
sources:
- resource: session:55cf7c20-16be-4a53-b249-7d04a19b5f6a
generated:
  by: pk/1.11.0
  at: 2026-12-22T04:44:06.654299+00:00
created_at: 2026-12-22T04:44:06.654299+00:00
updated_at: 2026-12-22T04:44:06.654299+00:00
revision: 0
---

## Delta

That error is most likely the website rule: the browser changed `http://` to `https://`, but the test page only speaks HTTP. My log agrees, since **no browser visit from the mini has reached the page**. If you hadn't opened `https://prometheusags.ai` in that window first, tell me, because the cause would then be something else.

So the full name can't be TailRemote's main address either, unless the website rule changes. That leaves the number address, which needs no name lookup and isn't covered by that rule.

I've restarted the same test page so it accepts the number address too. It's still visible only to the `test` tenant, and the number address works from this Mac.

**On the Mac mini, open this in the same incognito window, then in a normal window:**

`http://100.64.0.2:7443`

Include the `http://` part. If the browser warns that the site isn't secure, that's expected for this page, and you can choose to continue. Tell me whether you see **"It works"** in each window.

**If it works**, I'd switch the proposal to number addresses:
- **Better:** it wouldn't depend on someone's network, DNS settings or browsing history. The route can also still tell TailRemote which device is connecting, which it needs for its access checks.
- **Worse:** the address is harder to recognise, so TailRemote should show the computer's name beside it. It also needs more code in all three hosts than the one-word plan.
- **Unchanged:** the trade-offs you accepted still apply. The browser can't prove which computer answered, and clipboard sync and some shortcuts stay limited.

I haven't changed any TailRemote code, your website or the cluster settings. The only change to the tenant is the Mac mini you asked me to add.

## Root Cause

No explicit root-cause section was captured; preserve this as a session record, not an inferred diagnosis.

## Corrective Actions

Review and promote only reusable findings.

## Session Metadata

- Harness: claude-code
- Session: 55cf7c20-16be-4a53-b249-7d04a19b5f6a
- Captured: 2026-12-22T04:44:05.360708Z
- Project: /Volumes/T7/Projects/references/tailremote

## Changed Paths

- .agent-team/
- .agents/
- .claude/
- .codex/
- .kbd-orchestrator/
- .kimi-code/
- .minimax/
- .opencode/
- AGENTS.md
- CLAUDE.md
- PRODUCT.md
- openspec/
