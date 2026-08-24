#!/usr/bin/env python3
"""Crash-and-replay tests for edgekv.

WHAT THIS PROVES, AND WHAT IT DOES NOT
--------------------------------------
Every scenario below asserts the same one-directional guarantee:

    an ACKNOWLEDGED write is present after restart.

Nothing is asserted about writes that returned an error or that the process
died before answering. Those may or may not survive, and both outcomes are
correct — the record can be durable while the client never hears about it (the
window between fsync() returning and the reply reaching the caller cannot be
closed; see README.md). Asserting on them would be asserting something the
system never promised.

`kill -9` DOES NOT VERIFY THAT fsync IS NECESSARY. The page cache belongs to the
kernel, not to the process: when the process dies the kernel still writes those
pages out. Delete the fsync from wal_commit() and every test here still passes.
What these tests do verify is real — replay rebuilds state correctly, a torn
tail is detected and truncated, the log survives being appended to afterwards,
and acknowledged writes are all there. Proving fsync itself would require losing
the page cache, i.e. killing the machine (a forced VM power-off, or dm-flakey).

Run:  python3 test/crash_test.py
"""

import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
BIN = os.path.join(HERE, os.pardir, "edgekv")


class Edgekv:
    """One edgekv process, talking over pipes."""

    def __init__(self, wal, fault=None):
        env = os.environ.copy()
        env["EDGEKV_WAL"] = wal
        env.pop("EDGEKV_FAULT", None)
        if fault:
            env["EDGEKV_FAULT"] = fault
        self.p = subprocess.Popen(
            [BIN],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            env=env,
        )

    def send(self, line):
        """Send one command. Returns the reply, or None if the process died
        before answering — which is exactly what 'not acknowledged' means."""
        try:
            self.p.stdin.write(line + "\n")
            self.p.stdin.flush()
        except (BrokenPipeError, ValueError):
            return None
        reply = self.p.stdout.readline()
        return reply.strip() if reply else None

    def kill(self):
        """kill -9: no signal handler, no cleanup, no flush."""
        if self.p.poll() is None:
            self.p.kill()
        self.p.wait()

    def close(self):
        """Clean shutdown: close stdin so the REPL sees EOF and returns."""
        try:
            self.p.stdin.close()
        except (BrokenPipeError, ValueError):
            pass
        self.p.wait()


# --- test harness ---------------------------------------------------------

FAILURES = []


def check(cond, what):
    if not cond:
        FAILURES.append(what)
        print("    FAIL  " + what)
    return cond


def scratch():
    fd, path = tempfile.mkstemp(prefix="edgekv-", suffix=".wal")
    os.close(fd)
    os.unlink(path)          # start with no log at all
    return path


def scenario(fn):
    print("--- " + fn.__name__)
    before = len(FAILURES)
    wal = scratch()
    try:
        fn(wal)
    finally:
        if os.path.exists(wal):
            os.unlink(wal)
    if len(FAILURES) == before:
        print("    ok")


# --- scenarios ------------------------------------------------------------

def smoke_persistence(wal):
    """The baseline: does anything get persisted at all?

    If this fails and nothing else runs, engine_apply() is still the placeholder
    that only calls execute() — nothing is reaching the log."""
    db = Edgekv(wal)
    ok = db.send("SET hello world") == "+OK"
    db.close()

    db = Edgekv(wal)
    got = db.send("GET hello")
    db.close()

    if not check(ok and got == "$world",
                 "a value written in one run is readable in the next "
                 "(got %r) -- is engine_apply() still the TODO placeholder?"
                 % got):
        print("\n    Nothing is being persisted. Fill in engine_apply() in "
              "src/engine.c;\n    the remaining scenarios would all fail for "
              "the same reason.\n")
        sys.exit(1)


def kill9_after_acked_writes(wal):
    """20 acknowledged writes, then kill -9. All 20 must come back."""
    db = Edgekv(wal)
    acked = []
    for i in range(20):
        if db.send("SET k%d v%d" % (i, i)) == "+OK":
            acked.append(("k%d" % i, "v%d" % i))
    check(len(acked) == 20, "all 20 writes were acknowledged")
    db.kill()

    db = Edgekv(wal)
    for k, v in acked:
        check(db.send("GET " + k) == "$" + v,
              "acknowledged %s survived kill -9" % k)
    db.close()


def kill9_mixed_ops(wal):
    """SET, overwrite and DEL interleaved. Replay must reproduce the exact
    final state, not just the set of keys ever mentioned."""
    db = Edgekv(wal)
    db.send("SET a 1")
    db.send("SET b 2")
    db.send("SET a 99")          # overwrite
    db.send("SET c 3")
    db.send("DEL b")             # delete
    db.kill()

    db = Edgekv(wal)
    check(db.send("GET a") == "$99", "overwrite replayed in order")
    check(db.send("GET b") == "$(nil)", "delete replayed")
    check(db.send("GET c") == "$3", "untouched key intact")
    db.close()


def crash_after_fsync(wal):
    """Die between fsync() returning and the reply reaching the client.

    The client sees nothing, so this write was never acknowledged. But fsync
    DID return, so the record is on disk and must be there after restart.
    This is the acknowledgement gap, deliberately exercised."""
    db = Edgekv(wal, fault="crash_after_fsync")
    reply = db.send("SET x 1")
    check(reply is None, "process died before replying (no acknowledgement)")
    db.kill()

    db = Edgekv(wal)
    check(db.send("GET x") == "$1",
          "a record whose fsync returned is present even though it was "
          "never acknowledged")
    db.close()


def crash_before_fsync(wal):
    """Die after write() but before fsync().

    Nothing is asserted about the in-flight record — it was not acknowledged,
    so either outcome is allowed. What must hold is that everything already
    acknowledged is untouched."""
    db = Edgekv(wal)
    check(db.send("SET a 1") == "+OK", "first write acknowledged")
    check(db.send("SET b 2") == "+OK", "second write acknowledged")
    db.close()

    db = Edgekv(wal, fault="crash_before_fsync")
    db.send("SET c 3")
    db.kill()

    db = Edgekv(wal)
    check(db.send("GET a") == "$1", "earlier acknowledged write intact")
    check(db.send("GET b") == "$2", "earlier acknowledged write intact")
    # GET c: no assertion. It was never acknowledged.
    db.close()


def crash_mid_record(wal):
    """Die with half a record written — a torn tail.

    Three things must hold:
      1. the fragment is not applied
      2. earlier acknowledged writes are intact
      3. the log is REPAIRED, so the next append does not splice onto the
         fragment (which could form a line that looks perfectly valid)
    Point 3 is the one that matters: it is checked by writing more data after
    recovery and restarting a third time."""
    db = Edgekv(wal)
    check(db.send("SET a 1") == "+OK", "setup write acknowledged")
    db.close()
    clean_size = os.path.getsize(wal)

    db = Edgekv(wal, fault="crash_mid_record")
    db.send("SET longkey longvalue")
    db.kill()
    check(os.path.getsize(wal) > clean_size,
          "a partial record really was left on disk")

    db = Edgekv(wal)                       # this run replays and truncates
    check(db.send("GET a") == "$1", "earlier write intact")
    check(db.send("GET longkey") == "$(nil)", "torn record was not applied")
    check(os.path.getsize(wal) == clean_size,
          "log was truncated back to the last complete record")
    check(db.send("SET d 4") == "+OK", "new write accepted after recovery")
    db.close()

    db = Edgekv(wal)                       # third run: is the log still sane?
    check(db.send("GET a") == "$1", "still intact after append-post-recovery")
    check(db.send("GET d") == "$4",
          "the write made after recovery replays correctly -- the fragment "
          "did not poison the log")
    db.close()


def garbage_tail(wal):
    """Simulate a torn tail by appending an unterminated fragment by hand.

    Same shape as crash_mid_record, but with no cooperation from the program —
    this is what an interrupted write leaves behind, seen from outside."""
    db = Edgekv(wal)
    db.send("SET a 1")
    db.close()
    clean_size = os.path.getsize(wal)

    with open(wal, "ab") as f:
        f.write(b"SET ghost boo")          # no trailing newline

    db = Edgekv(wal)
    check(db.send("GET a") == "$1", "record before the fragment intact")
    check(db.send("GET ghost") == "$(nil)", "fragment not applied")
    check(os.path.getsize(wal) == clean_size, "fragment truncated away")
    db.close()


def empty_and_missing_log(wal):
    """First-ever run has no log; an empty log is also not an error."""
    db = Edgekv(wal)                       # wal does not exist yet
    check(db.send("GET anything") == "$(nil)", "missing log starts empty")
    db.close()

    open(wal, "wb").close()                # zero-byte log
    db = Edgekv(wal)
    check(db.send("GET anything") == "$(nil)", "empty log starts empty")
    check(db.send("SET a 1") == "+OK", "writable after an empty start")
    db.close()


def reads_are_not_logged(wal):
    """GET must not append anything. If it did, every read would cost an fsync
    and the log would grow without any state change."""
    db = Edgekv(wal)
    db.send("SET a 1")
    db.close()
    size = os.path.getsize(wal)

    db = Edgekv(wal)
    for _ in range(50):
        db.send("GET a")
        db.send("GET nosuchkey")
        db.send("NONSENSE COMMAND HERE")   # CMD_BAD must not be logged either
    db.close()

    check(os.path.getsize(wal) == size,
          "50 reads and bad commands added nothing to the log")


SCENARIOS = [
    smoke_persistence,
    kill9_after_acked_writes,
    kill9_mixed_ops,
    crash_after_fsync,
    crash_before_fsync,
    crash_mid_record,
    garbage_tail,
    empty_and_missing_log,
    reads_are_not_logged,
]


def main():
    if not os.path.exists(BIN):
        print("edgekv binary not found at %s -- run `make` first" % BIN)
        return 1

    for s in SCENARIOS:
        scenario(s)

    print()
    if FAILURES:
        print("%d check(s) FAILED:" % len(FAILURES))
        for f in FAILURES:
            print("  - " + f)
        return 1
    print("all crash tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
