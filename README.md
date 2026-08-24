# edgekv

A small key-value store in C, built around a single guarantee:

> **An acknowledged write is never lost.**

`SET` / `GET` / `DEL` over a text protocol, with a write-ahead log that makes
every acknowledged mutation survive a crash. The point of the project is not the
feature list — it is being able to explain exactly what that guarantee costs and
where its edges are.

---

## Build and run

```sh
make                        # builds ./edgekv
make test                   # unit tests, under ASan/UBSan
python3 test/crash_test.py  # crash-and-replay tests (needs ./edgekv built)
```
---

## Design

### The log is the database

There is no second persistent structure. The in-memory map of keys to values is
**volatile**, so the only thing that survives a restart is the log file.

### Write-ahead ordering

Every mutation goes through the same sequence, and the order is not negotiable:

```
wal_commit()   write the record, fsync it
     ↓
execute()      mutate the in-memory store
     ↓
+OK            acknowledge the client
```

The reason for log-before-memory is **not** crash safety. Memory is volatile, so
after a crash it gets rebuilt from the log regardless of which happened first.
The reason is that writing can *fail*:

- **log ahead of memory** — the next replay applies the record and the gap
  closes by itself
- **memory ahead of log** — the data is gone permanently, and it cannot be rolled
  back, because `store_set()` frees the old value before installing the new one

Log-first is what keeps the system on the recoverable side of that asymmetry.


### Log format

One command per line, stored verbatim, terminated by `\n`:

```
SET a 1
SET b 22
DEL a
```

### Failure policy: a failed write is fatal

`wal_commit()` returns `void`. There is no error to hand back, because every
failure path prints to stderr and calls `_exit()`.

---

## Architecture

One hard boundary runs through the project: `execute()`. The storage side knows
nothing about I/O, and the I/O side knows nothing about how state is stored.
Everything crossing that line does so as a `Command` going in and a `Response`
coming out.

| Module | Responsibility | Knows about |
|---|---|---|
| `store` | key → value map | nothing else |
| `cmd` | one line of text → a `Command` | nothing else |
| `dispatch` | `execute()`: a `Command` → store calls → a `Response` | `store`, `cmd` |
| `wal` | persist commands; rebuild them on startup | `CmdOp`, files |
| `engine` | sequences `wal_commit` → `execute`; owns startup order | `store`, `wal` |
| `main` | REPL: read a line, apply it, print the response | `engine`, `cmd` |

`wal` deliberately does **not** know about `store` or `execute()`. Recovery hands
each recovered record to a callback the caller supplies, which is what lets the
replay path be tested without constructing a store at all.

---

## Not implemented

Deliberately out of scope, with what each omission costs:

- **checkpoints / snapshots** — startup replays the entire log, so start time
  grows with history
- **compaction** — the log grows without bound; `SET a 1` a thousand times
  leaves a thousand records
- **group commit** — every write pays its own `fsync`
- **checksums** — bit rot is undetected (truncation is not; see above)
- **segment rotation** — one file, forever
- **networking** — stdin only. The `execute()` boundary exists so a socket layer
  could be added without touching the storage side, but no such layer is written
- **concurrency** — single process, single thread, no locking anywhere
- **escaping** — keys and values cannot contain whitespace

---

## Testing

`make test` compiles each file under `test/` into its own binary and runs it
with AddressSanitizer and UndefinedBehaviorSanitizer enabled.
