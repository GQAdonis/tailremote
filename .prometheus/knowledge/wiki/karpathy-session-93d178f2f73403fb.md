---
type: SessionRecord
id: karpathy-session-93d178f2f73403fb
title: Karpathy session 93d178f2f734
tags:
- karpathy
- session-learning
sources:
- resource: session:55cf7c20-16be-4a53-b249-7d04a19b5f6a
generated:
  by: pk/1.11.0
  at: 2026-12-21T17:19:23.934743+00:00
created_at: 2026-12-21T17:19:23.934743+00:00
updated_at: 2026-12-21T17:19:23.934743+00:00
revision: 0
---

## Delta

TailRemote is now at `/Applications/TailRemote.app`, and the copy in `~/Applications` is gone. The signature still verifies after the move.

I also repointed the CLI link at `/opt/homebrew/bin/tailremote` to the new location, since it would otherwise have been left dangling; `tailremote status` runs from it.

If you rebuild later, `./macos/install.sh` installs to `~/Applications` again, so you would end up with two copies unless you move it again.

## Root Cause

No explicit root-cause section was captured; preserve this as a session record, not an inferred diagnosis.

## Corrective Actions

Review and promote only reusable findings.

## Session Metadata

- Harness: claude-code
- Session: 55cf7c20-16be-4a53-b249-7d04a19b5f6a
- Captured: 2026-12-21T17:03:56.692682Z
- Project: /Volumes/T7/Projects/references/tailremote

## Changed Paths

- No changed paths detected.
