# edgekv

A small key-value store in C, built around a single guarantee:

> **An acknowledged write is never lost.**

`SET` / `GET` / `DEL` over a text protocol, with a write-ahead log that makes
every acknowledged mutation survive a crash. The point of the project is not the
feature list — it is being able to explain exactly what that guarantee costs and
where its edges are.

## Build

```sh
make          # builds ./edgekv
make test     # builds and runs each test/*.c as its own binary, under ASan/UBSan
```

Linux only. The design depends on `fsync()` meaning what POSIX says it means;
macOS requires `F_FULLFSYNC` to get the same behaviour, so the durability claims
do not hold there.

## Run

```
$ ./edgekv
SET greeting hello
+OK
GET greeting
$hello
DEL greeting
+OK
GET greeting
$(nil)
```

Input is one command per line on stdin. Responses are one line each: `+OK`,
`$<value>`, `$(nil)`, or `-ERR <reason>`.

## Design

### The log is the database

There is no second persistent structure. The in-memory hash of keys to values is
**volatile**, so the only thing that survives a restart is the log file.

The price is paid at startup (the whole log is replayed) and in disk usage (the
file only grows). Real systems solve those with checkpoints and compaction;
neither is implemented here — see [Not implemented](#not-implemented).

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

### The guarantee is one-directional

**Acknowledged writes are never lost.** That direction is enforceable, because
the acknowledgement is the last step and the ordering before it is entirely
under our control.

**Un-acknowledged writes may or may not exist.** That direction is *not*
claimable. `fsync()` returns at t₁ and the client learns about it at t₂; a crash
in between, or a lost `+OK` on the wire, leaves a record that is durable but
never confirmed. This is the two generals problem and it has no solution: every
real system lives with it. It is why `SET` and `DEL` are idempotent: a client
that times out can simply retry.

The crash tests are written to match: they assert that every acknowledged write
is present after restart, and assert *nothing* about commands that returned an
error or timed out.

### Log format

One command per line, stored verbatim, terminated by `\n`:

```
SET a 1
SET b 22
DEL a
```

`cat` is a working debugging tool, and replay reuses the same
`cmd_parse_line()` the REPL uses. The cost is that keys and values cannot
contain whitespace.

**Truncation is self-detecting.** Records are only ever appended, so an
interrupted write can only leave an incomplete line *at the end of the file*.
That line is missing its `\n`, and that is the whole check. No checksum is
needed to detect it.

### Failure policy: a failed write is fatal

`wal_commit()` returns `void`. There is no error to hand back, because every
failure path prints to stderr and calls `_exit()`.

Once a write has failed, the file may hold a partial line. If the process kept
running and appended the next record, the fragment and the new record would
splice together, and the result can look perfectly valid:

```
"SET "  +  "DEL x\n"   →   "SET DEL x\n"     ← a well-formed record. Undetectable.
```

Dying is what guarantees a partial line can only ever sit at the end of the
file, which is exactly the shape replay knows how to handle.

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
| `main` | REPL: read a line, apply it, print the response | all of the above |

`wal` deliberately does **not** know about `store` or `execute()`. Recovery hands
each recovered record to a callback the caller supplies, which is what lets the
replay path be tested without constructing a store at all.

`struct Store` and `struct Wal` are opaque: their definitions live in the `.c`
files, so no caller can reach a field and no caller has to change when the
internals do.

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
