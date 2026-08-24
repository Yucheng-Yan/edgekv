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

Linux only. The design depends on `fsync()` meaning what POSIX says it means;
macOS requires `F_FULLFSYNC` for the same behaviour, so the durability claims do
not hold there.

```
$ ./edgekv
SET greeting hello
+OK
GET greeting
$hello
^D
$ ./edgekv
GET greeting
$hello                      ← survived the restart
```

Input is one command per line on stdin; each response is one line: `+OK`,
`$<value>`, `$(nil)`, or `-ERR <reason>`. The log defaults to `./edgekv.wal`,
overridable with `EDGEKV_WAL`.

---

## Design

### The log is the database

There is no second persistent structure. The in-memory map of keys to values is
**volatile**, so the only thing that survives a restart is the log file — and
the in-memory state is a *derived view*, rebuilt by replaying that log from the
beginning on every start.

The alternative — serialising the whole store after each change — costs time
proportional to the size of the database on every single write. Appending one
record costs time proportional to *that record*, no matter how large the
database is. That is the entire reason WAL exists.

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
never confirmed. This is the two generals problem and it has no solution — every
real system lives with it. It is why `SET` and `DEL` are idempotent: a client
that times out can simply retry.

The crash tests are written to match. They assert that every acknowledged write
is present after restart, and assert *nothing* about commands that returned an
error or that the process died before answering. `crash_after_fsync` exercises
exactly that gap: the record is durable and the client never heard about it.

### Log format

One command per line, stored verbatim, terminated by `\n`:

```
SET a 1
SET b 22
DEL a
```

`cat` is a working debugging tool, and replay reuses the same
`cmd_parse_line()` the REPL uses. The cost is that keys and values cannot
contain whitespace — though the parser already imposed that, since it splits on
spaces.

**Truncation is self-detecting.** Records are only ever appended, so an
interrupted write can only leave an incomplete line *at the end of the file*.
That line is missing its `\n`, and that is the whole check. No checksum is
needed to detect it.

### Failure policy: a failed write is fatal

`wal_commit()` returns `void`. There is no error to hand back, because every
failure path prints to stderr and calls `_exit()`.

This is not laziness — it is what makes the truncation check above complete.
Once a write has failed, the file may hold a partial line. If the process kept
running and appended the next record, the fragment and the new record would
splice together, and the result can look perfectly valid:

```
"SET "  +  "DEL x\n"   →   "SET DEL x\n"     ← a well-formed record. Undetectable.
```

Dying is what guarantees a partial line can only ever sit at the end of the
file, which is exactly the shape replay knows how to handle. **The writer dies so
the reader's check stays complete** — the two ends are one design.

The cost is real: a full disk takes the whole process down, with no degradation
to read-only service. That is defensible for a single node with no replica — the
server can no longer honour durability, so continuing to accept writes would
mean lying to clients. PostgreSQL makes the same call (it PANICs on WAL write
failure), though it has standbys to fall back on and this does not.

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

That callback is also what makes recovery safe by construction:

```
normal write:   engine_apply()  →  wal_commit()  →  execute()
recovery:       wal_replay()    →  apply cb      →  execute()
```

Both paths share `execute()`; only one passes through `wal_commit()`. Replay
therefore cannot re-log what it is replaying, and no "am I recovering?" flag
exists anywhere — the structure guarantees it.

`struct Store`, `struct Wal` and `struct Engine` are opaque: their definitions
live in the `.c` files, so no caller can reach a field and no caller has to
change when the internals do.

---

## What durability costs

```sh
gcc -std=c11 -O2 -D_GNU_SOURCE -Isrc -o bench/bench \
    bench/bench.c src/store.c src/cmd.c src/dispatch.c src/wal.c src/engine.c
./bench/bench 5000
```

The same write workload runs twice — once normally, once with `EDGEKV_NO_FSYNC`
set so `wal_commit()` skips the `fsync`. Everything else is identical, so the
ratio isolates the cost of the guarantee.

```
  5000 SET operations, 64 distinct keys

  durable (fsync per write)      ~X ops/s
  fsync disabled                 ~Y ops/s

  cost of durability: Nx
```

The numbers depend entirely on the storage underneath — an NVMe SSD, a spinning
disk, and a container's overlay filesystem differ by orders of magnitude. Run it
on the machine you intend to quote.

This measures the storage path only: format the record, write, fsync, mutate
memory. No protocol parsing, no pipe, no client — anything else would be noise
on top of a difference of three orders of magnitude. The key space is kept small
because the store is a fixed array with a linear scan, and a large key space
would charge the measurement for lookup cost that has nothing to do with
durability.

---

## Tradeoffs

Each of these was a real choice with a real cost.

**Durability vs throughput.** Every mutation pays a full `fsync` — see the
numbers above. Group commit (batch N records, one `fsync`) would trade
acknowledgement latency for throughput. Not implemented; the seam for it is the
`write`/`fsync` pair inside `wal_commit()`.

**Delimiter framing vs length prefixes.** A `\n`-delimited text log makes
truncation self-detecting, lets replay reuse the existing parser, and keeps the
file human-readable. Length-prefixed binary records would allow arbitrary bytes
in values, at the cost of a second parser and a hand-written client just to
inspect the log. The restriction on whitespace was already imposed by the
command parser, so the delimiter approach adds no new limitation.

**No checksums.** CRC would catch bit rot, but the shape of corruption this
system actually faces — an interrupted write — is already caught by the missing
`\n`, more simply and with no false negatives. Bit rot is left to the
filesystem. Adding a checksum would mean a binary format and a length field, and
a corrupt length field is a new failure mode that the checksum itself cannot
guard against before allocation.

**Die on write failure vs degrade to read-only.** Covered above. Read-only
degradation would keep `GET` serving, but it leaves a damaged log that later
appends would corrupt further, and clients cannot distinguish a temporary
refusal from a permanent one.

**A separate engine layer vs threading the WAL through `execute()`.** Passing a
`Wal *` into `execute()` would avoid one file, but replay would then have to pass
NULL to avoid re-logging — a special case that is easy to get wrong and silent
when you do. A separate layer means recovery simply calls the lower function.

**Fixed array vs hash table for the store.** The store is a fixed-size array
with a linear scan. The project's subject is the durability path, not lookup
complexity; the opaque `Store *` means a hash table can replace it without
touching a single caller.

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

`python3 test/crash_test.py` drives the built binary over pipes: write commands,
record which ones were acknowledged, `kill -9`, restart, and assert every
acknowledged key is present. Nine scenarios, including fault injection at three
points inside `wal_commit()` (`EDGEKV_FAULT` = `crash_mid_record`,
`crash_before_fsync`, `crash_after_fsync`), a hand-corrupted log tail, and a
check that reads never append anything.

**A note on what `kill -9` actually proves.** It does **not** verify that
`fsync` is necessary. The page cache belongs to the kernel, not to the process —
when the process dies the kernel still writes those pages out, so deleting
`wal_commit`'s `fsync` entirely would leave every crash test passing. What
`kill -9` does verify is real: that replay reconstructs state correctly, that an
interrupted record is recognised and truncated, that the log survives being
appended to after recovery, and that acknowledged writes are all present.

Verifying `fsync` itself requires losing the page cache, which means killing the
whole machine — a forced VM power-off, or `dm-flakey` to simulate dropping
un-flushed writes. The fault injection points around `fsync` cover the ordering
window in between.
