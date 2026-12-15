# Import results

`omonkey import /path/to/pack` prints one JSON object and exits 0 only if that import succeeded. An unrelated audio, keyboard or lock-state warning does not make it fail. The client waits up to three seconds for the initial reply. If the daemon stays connected without finishing its reply, the client reports `Timed out waiting for import.`; a closed connection without a complete reply or malformed JSON yields `Invalid daemon response.`. Both exit 1 without resubmitting the path. After acceptance, the client waits up to three minutes for conversion; a timed-out reply or overall wait also exits 1. A client timeout does not cancel work in the daemon.

`omonkey import` without a path returns immediately. `ok: true` means the chooser request was accepted, not that a pack was installed. If the chooser loses its portal owner, the request fails and another import can start. Dismissing the chooser ends the request without an error or installation.

Accepted imports return an opaque `importId`. `omonkey import-status <importId>` returns `importing: true` while that request is pending. Once `importing` is false, `ok` and `error` describe its outcome. `busy` still describes the whole library. The daemon retains up to 32 completed results in memory; an unknown, expired or pre-restart ID returns an error rather than another import's result.

With an older daemon that accepts an explicit-path import without an `importId`, the CLI does not submit the path again. It polls `status` until `busy` is false and returns that final health result. Such daemons cannot report success or failure for an individual import.

Use `omonkey status` for overall daemon health. Its `ok`, `error`, `busy` and `importing` keep their original meanings. Like other control commands, both forms accept `--json`.
