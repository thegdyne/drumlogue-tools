/* Counts the work a unit does, inside an imitated drumlogue chip (a plugin for qemu-arm).
 * Counting gives the same answer on every computer. Timing it would only measure the computer.
 * load.cc marks what to count with a system call that doesn't exist: MARK, 1 to start and 0 to stop, and a number for it. */
#include <glib.h>
#include <qemu-plugin.h>
#include <stdio.h>
#include <string.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
#define MARK 0xD08
typedef struct { uint64_t n, sum, max; } tally;
static GHashTable *tallies, *asked;
static struct qemu_plugin_scoreboard *board;
static qemu_plugin_u64 steps;
static FILE *out;
static int64_t open_id = -1;
static uint64_t began;

/* Dividing and square roots take many times longer than anything else here. Wide NEON takes two goes. */
static int weight(const uint8_t *b, size_t size) {
  if (size != 4) return 1;
  const uint32_t arm = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24, thumb = arm << 16 | arm >> 16;
  const uint32_t both[2] = {arm, thumb};
  for (int i = 0; i < 2; ++i) {
    const uint32_t x = both[i];
    if (i && (x >> 28) != 0xE && (x >> 28) != 0xF) continue;
    if ((x & 0x0FB00E50) == 0x0E800A00 && (x >> 28) != 0xF) return x & 0x100 ? 16 : 8;  /* divide, double or single */
    if ((x & 0x0FBF0ED0) == 0x0EB10AC0 && (x >> 28) != 0xF) return x & 0x100 ? 16 : 8;  /* square root */
  }
  if ((arm & 0xFE000040) == 0xF2000040) return 2;
  return 1;
}

static void on_block(qemu_plugin_id_t id, struct qemu_plugin_tb *tb) {
  (void)id;
  uint64_t cost = 0;
  for (size_t i = 0; i < qemu_plugin_tb_n_insns(tb); ++i) {
    const struct qemu_plugin_insn *in = qemu_plugin_tb_get_insn(tb, i);
    uint8_t b[4] = {0};
    const size_t size = qemu_plugin_insn_size(in);
    qemu_plugin_insn_data(in, b, size > 4 ? 4 : size);
    cost += weight(b, size);
  }
  qemu_plugin_register_vcpu_tb_exec_inline_per_vcpu(tb, QEMU_PLUGIN_INLINE_ADD_U64, steps, cost);
}

static void on_call(qemu_plugin_id_t id, unsigned cpu, int64_t num, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                    uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8) {
  (void)id; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7; (void)a8;
  if (num == MARK) {
    if (a1) { open_id = (int64_t)a2; began = qemu_plugin_u64_get(steps, cpu); return; }
    const uint64_t cost = qemu_plugin_u64_get(steps, cpu) - began;
    tally *t = g_hash_table_lookup(tallies, GINT_TO_POINTER((int)a2));
    if (!t) { t = g_new0(tally, 1); g_hash_table_insert(tallies, GINT_TO_POINTER((int)a2), t); }
    t->n++; t->sum += cost; if (cost > t->max) t->max = cost;
    open_id = -1;
    return;
  }
  /* A new thread or timer could work away out of sight, so those count at any time. Anything else only while rendering. */
  const int hidden = num == 120 || num == 435 || num == 190 || num == 2 || num == 104 || num == 257;
  const int harmless = num == 263 || num == 78 || num == 403 || num == 240; /* the time, and waiting for a lock */
  if (hidden || (open_id >= 0 && !harmless)) {
    gpointer key = GINT_TO_POINTER((int)num);
    g_hash_table_insert(asked, key, GINT_TO_POINTER(GPOINTER_TO_INT(g_hash_table_lookup(asked, key)) + 1));
  }
}

static void at_end(qemu_plugin_id_t id, void *p) {
  (void)id; (void)p;
  GHashTableIter i; gpointer k, v;
  g_hash_table_iter_init(&i, tallies);
  while (g_hash_table_iter_next(&i, &k, &v)) { const tally *t = v; fprintf(out, "count %d %" G_GUINT64_FORMAT " %" G_GUINT64_FORMAT " %" G_GUINT64_FORMAT "\n", GPOINTER_TO_INT(k), t->n, t->sum, t->max); }
  g_hash_table_iter_init(&i, asked);
  while (g_hash_table_iter_next(&i, &k, &v)) fprintf(out, "call %d %d\n", GPOINTER_TO_INT(k), GPOINTER_TO_INT(v));
  fprintf(out, "end\n");
  fclose(out);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc, char **argv) {
  (void)info;
  if (argc < 1 || strncmp(argv[0], "out=", 4) || !(out = fopen(argv[0] + 4, "w"))) return 1;
  tallies = g_hash_table_new(NULL, NULL); asked = g_hash_table_new(NULL, NULL);
  board = qemu_plugin_scoreboard_new(sizeof(uint64_t)); steps = qemu_plugin_scoreboard_u64(board);
  qemu_plugin_register_vcpu_tb_trans_cb(id, on_block);
  qemu_plugin_register_vcpu_syscall_cb(id, on_call);
  qemu_plugin_register_atexit_cb(id, at_end, NULL);
  return 0;
}
