/* ---------------------------------------------------------------------------
 * wal - a write ahead log generator
 *
 * It only knows the operation to be commited and the path to store the log
 * 
 * OWNERSHIP - It onws the handle of wal.
 * 
 * INVARIANTS - all of these must hold whenever any wal_* function returns:
 *	I1. The path of the log
 *	I2. The command op  *
 * ------------------------------------------------------------------------- */
typedef struct Wal Wal;
typedef int (*WalApplyFn)(void *ctx, CmdOp op, const char *key, const char *val);


Wal *wal_open(const char *path);

void wal_close(Wal *w);

void wal_commit(Wal *w, CmdOp op, const char *key, const cahr *val);

int wal_replay(const char *path, WalApplyFn apply, void *ctx);
