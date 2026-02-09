/*
 * Sudoku Solver — constraint propagation + human techniques + backtracking
 *
 * Representation:
 *   grid[81]      — placed values (1-9), 0 if unsolved
 *   cands[81]     — bitmask of remaining candidates per cell (bits 0-8 = digits 1-9)
 *   row_mask[d][r] — bitmask of columns in row r where digit d is still candidate
 *   col_mask[d][c] — bitmask of rows in column c where digit d is still candidate
 *   box_mask[d][b] — bitmask of box-positions in box b where digit d is still candidate
 *
 * Technique hierarchy (applied in order):
 *   1. Naked singles    (via propagation in place/eliminate)
 *   2. Hidden singles
 *   3. Pointing pairs/triples
 *   4. Box-line reduction
 *   5. Naked pairs
 *   6. Hidden pairs
 *   7. Naked triples
 *   8. Hidden triples
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef uint16_t u16;
typedef uint8_t  u8;

/* ── Lookup tables (constant after init) ──────────────────────────── */

static u8 cell_row[81];
static u8 cell_col[81];
static u8 cell_box[81];
static u8 cell_boxpos[81];
static u8 peers[81][20];
static u8 box_cell[9][9];

static void init_tables(void) {
    for (int i = 0; i < 81; i++) {
        int r = i / 9, c = i % 9;
        cell_row[i] = r;
        cell_col[i] = c;
        cell_box[i] = (r / 3) * 3 + c / 3;
        cell_boxpos[i] = (r % 3) * 3 + c % 3;

        int p = 0;
        for (int cc = 0; cc < 9; cc++)
            if (cc != c) peers[i][p++] = r * 9 + cc;
        for (int rr = 0; rr < 9; rr++)
            if (rr != r) peers[i][p++] = rr * 9 + c;
        int br = (r / 3) * 3, bc = (c / 3) * 3;
        for (int dr = 0; dr < 3; dr++)
            for (int dc = 0; dc < 3; dc++) {
                int rr = br + dr, cc = bc + dc;
                if (rr != r && cc != c) peers[i][p++] = rr * 9 + cc;
            }
    }
    for (int b = 0; b < 9; b++)
        for (int bp = 0; bp < 9; bp++)
            box_cell[b][bp] = (b / 3) * 27 + (bp / 3) * 9 + (b % 3) * 3 + bp % 3;
}

/* ── Puzzle state (mutable, reset per puzzle) ─────────────────────── */

static u8  grid[81];
static u16 cands[81];
static u16 row_mask[9][9];  /* row_mask[digit][row] */
static u16 col_mask[9][9];  /* col_mask[digit][col] */
static u16 box_mask[9][9];  /* box_mask[digit][box] */
static int unsolved;

/* ── Core operations ──────────────────────────────────────────────── */

/* Remove digit d as candidate from cell i.
 * Returns:  i if cell i became a naked single, -1 if no action, -2 if contradiction. */
static inline int eliminate(int i, int d) {
    u16 m   = 1 << d;
    u16 old = cands[i];
    if (!(old & m)) return -1;

    u16 rem = old ^ m;
    cands[i] = rem;

    row_mask[d][cell_row[i]]    &= ~(1 << cell_col[i]);
    col_mask[d][cell_col[i]]    &= ~(1 << cell_row[i]);
    box_mask[d][cell_box[i]]    &= ~(1 << cell_boxpos[i]);

    if (!rem) return -2;
    return (!(rem & (rem - 1))) ? i : -1;  /* single bit left? */
}

/* Place digit d (0-indexed) in cell i, propagate naked singles via peers. */
static void place(int i, int d) {
    int r  = cell_row[i], c = cell_col[i];
    int b  = cell_box[i], bp = cell_boxpos[i];

    /* clear cell from all digit masks */
    for (int dd = 0; dd < 9; dd++) {
        row_mask[dd][r] &= ~(1 << c);
        col_mask[dd][c] &= ~(1 << r);
        box_mask[dd][b] &= ~(1 << bp);
    }

    /* digit d is fully placed in this row/col/box */
    row_mask[d][r] = 0;
    col_mask[d][c] = 0;
    box_mask[d][b] = 0;

    grid[i]  = d + 1;
    cands[i] = 0;
    unsolved--;

    /* eliminate d from all peers, collect any triggered naked singles */
    int naked[20], nc = 0;
    for (int p = 0; p < 20; p++) {
        int ns = eliminate(peers[i][p], d);
        if (ns == -2) { unsolved = -1; return; }
        if (ns >= 0)  naked[nc++] = ns;
    }

    /* cascade: place any naked singles found */
    for (int n = 0; n < nc; n++) {
        if (!cands[naked[n]]) continue;
        place(naked[n], __builtin_ctz(cands[naked[n]]));
    }
}

/* ── Puzzle initialization ────────────────────────────────────────── */

static void init_puzzle(const char *s) {
    unsolved = 81;
    memset(grid, 0, sizeof(grid));
    for (int i = 0; i < 81; i++) cands[i] = 0x1FF;
    for (int d = 0; d < 9; d++)
        for (int u = 0; u < 9; u++) {
            row_mask[d][u] = 0x1FF;
            col_mask[d][u] = 0x1FF;
            box_mask[d][u] = 0x1FF;
        }
    for (int i = 0; i < 81; i++)
        if (s[i] >= '1' && s[i] <= '9')
            place(i, s[i] - '1');
}

/* ── Technique: Hidden singles ────────────────────────────────────── */

static int hidden_singles(void) {
    for (int d = 0; d < 9; d++) {
        for (int r = 0; r < 9; r++) {
            u16 m = row_mask[d][r];
            if (m && !(m & (m - 1))) {
                place(r * 9 + __builtin_ctz(m), d);
                return 1;
            }
        }
        for (int c = 0; c < 9; c++) {
            u16 m = col_mask[d][c];
            if (m && !(m & (m - 1))) {
                place(__builtin_ctz(m) * 9 + c, d);
                return 1;
            }
        }
        for (int b = 0; b < 9; b++) {
            u16 m = box_mask[d][b];
            if (m && !(m & (m - 1))) {
                place(box_cell[b][__builtin_ctz(m)], d);
                return 1;
            }
        }
    }
    return 0;
}

/* ── Helper: propagate pending naked singles from eliminate results ── */

static inline int propagate_naked(int *naked, int nc) {
    for (int n = 0; n < nc; n++) {
        if (!cands[naked[n]]) continue;
        place(naked[n], __builtin_ctz(cands[naked[n]]));
        if (unsolved <= 0) return 1;
    }
    return 0;
}

/* ── Technique: Pointing pairs/triples ────────────────────────────── */
/* If a digit in a box is confined to one row/col, eliminate it from
 * the rest of that row/col outside this box. */

static int pointing(void) {
    int changed = 0;

    for (int d = 0; d < 9; d++) {
        int naked[27], nc = 0;

        for (int b = 0; b < 9; b++) {
            u16 m = box_mask[d][b];
            if (!m) continue;

            int br = (b / 3) * 3;
            int bc = (b % 3) * 3;

            /* confined to a single row? (bits 0-2 = row0, 3-5 = row1, 6-8 = row2) */
            if ((m & 0x007) == m || (m & 0x038) == m || (m & 0x1C0) == m) {
                int lr = (m & 0x007) ? 0 : (m & 0x038) ? 1 : 2;
                int r = br + lr;
                for (int c = 0; c < 9; c++) {
                    if (c / 3 == b % 3) continue;
                    int cell = r * 9 + c;
                    if (!(cands[cell] & (1 << d))) continue;
                    int ns = eliminate(cell, d);
                    if (ns == -2) { unsolved = -1; return 1; }
                    if (ns >= 0) naked[nc++] = ns;
                    changed = 1;
                }
            }

            /* confined to a single column? (bits 0,3,6 = col0; 1,4,7 = col1; 2,5,8 = col2) */
            if ((m & 0x049) == m || (m & 0x092) == m || (m & 0x124) == m) {
                int lc = (m & 0x049) ? 0 : (m & 0x092) ? 1 : 2;
                int c = bc + lc;
                for (int r = 0; r < 9; r++) {
                    if (r / 3 == b / 3) continue;
                    int cell = r * 9 + c;
                    if (!(cands[cell] & (1 << d))) continue;
                    int ns = eliminate(cell, d);
                    if (ns == -2) { unsolved = -1; return 1; }
                    if (ns >= 0) naked[nc++] = ns;
                    changed = 1;
                }
            }
        }

        propagate_naked(naked, nc);
        if (unsolved <= 0) return 1;
    }
    return changed;
}

/* ── Technique: Box-line reduction ────────────────────────────────── */
/* If a digit in a row/col is confined to one box, eliminate it from
 * the rest of that box. (Dual of pointing.) */

static int box_line(void) {
    int changed = 0;

    for (int d = 0; d < 9; d++) {
        int naked[18], nc = 0;

        /* row-based */
        for (int r = 0; r < 9; r++) {
            u16 m = row_mask[d][r];
            if (!m) continue;
            if (!((m & 0x007) == m || (m & 0x038) == m || (m & 0x1C0) == m)) continue;

            int bc = (m & 0x007) ? 0 : (m & 0x038) ? 3 : 6;
            int br = (r / 3) * 3;
            for (int rr = br; rr < br + 3; rr++) {
                if (rr == r) continue;
                for (int cc = bc; cc < bc + 3; cc++) {
                    int cell = rr * 9 + cc;
                    if (!(cands[cell] & (1 << d))) continue;
                    int ns = eliminate(cell, d);
                    if (ns == -2) { unsolved = -1; return 1; }
                    if (ns >= 0) naked[nc++] = ns;
                    changed = 1;
                }
            }
        }

        /* column-based */
        for (int c = 0; c < 9; c++) {
            u16 m = col_mask[d][c];
            if (!m) continue;
            if (!((m & 0x007) == m || (m & 0x038) == m || (m & 0x1C0) == m)) continue;

            int br = (m & 0x007) ? 0 : (m & 0x038) ? 3 : 6;
            int bc = (c / 3) * 3;
            for (int rr = br; rr < br + 3; rr++) {
                for (int cc = bc; cc < bc + 3; cc++) {
                    if (cc == c) continue;
                    int cell = rr * 9 + cc;
                    if (!(cands[cell] & (1 << d))) continue;
                    int ns = eliminate(cell, d);
                    if (ns == -2) { unsolved = -1; return 1; }
                    if (ns >= 0) naked[nc++] = ns;
                    changed = 1;
                }
            }
        }

        propagate_naked(naked, nc);
        if (unsolved <= 0) return 1;
    }
    return changed;
}

/* ── Technique: Naked pairs ───────────────────────────────────────── */
/* Two cells in a unit with identical 2-candidate sets → eliminate those
 * digits from all other cells in the unit. */

static int naked_pairs_in_unit(int cells[9]) {
    for (int i = 0; i < 8; i++) {
        u16 m1 = cands[cells[i]];
        if (__builtin_popcount(m1) != 2) continue;
        for (int j = i + 1; j < 9; j++) {
            if (cands[cells[j]] != m1) continue;
            for (int k = 0; k < 9; k++) {
                if (k == i || k == j) continue;
                u16 elim = cands[cells[k]] & m1;
                if (!elim) continue;
                while (elim) {
                    int dd = __builtin_ctz(elim);
                    elim &= elim - 1;
                    int ns = eliminate(cells[k], dd);
                    if (ns == -2) { unsolved = -1; return 1; }
                    if (ns >= 0) {
                        place(ns, __builtin_ctz(cands[ns]));
                        if (unsolved <= 0) return 1;
                    }
                }
                return 1;
            }
        }
    }
    return 0;
}

static int naked_pairs(void) {
    int unit[9];
    for (int r = 0; r < 9; r++) {
        for (int c = 0; c < 9; c++) unit[c] = r * 9 + c;
        if (naked_pairs_in_unit(unit)) return 1;
    }
    for (int c = 0; c < 9; c++) {
        for (int r = 0; r < 9; r++) unit[r] = r * 9 + c;
        if (naked_pairs_in_unit(unit)) return 1;
    }
    for (int b = 0; b < 9; b++) {
        for (int bp = 0; bp < 9; bp++) unit[bp] = box_cell[b][bp];
        if (naked_pairs_in_unit(unit)) return 1;
    }
    return 0;
}

/* ── Technique: Hidden pairs ──────────────────────────────────────── */
/* Two digits in a unit that only appear in the same 2 cells → eliminate
 * all other candidates from those cells. */

static int hidden_pairs_in_masks(u16 masks[9], int unit_cells_from_bit[9]) {
    int valid[9], nv = 0;
    for (int d = 0; d < 9; d++)
        if (__builtin_popcount(masks[d]) == 2)
            valid[nv++] = d;

    for (int i = 0; i < nv; i++) {
        u16 m1 = masks[valid[i]];
        for (int j = i + 1; j < nv; j++) {
            if (masks[valid[j]] != m1) continue;
            u16 pair = (1 << valid[i]) | (1 << valid[j]);
            int found = 0;
            u16 m = m1;
            while (m) {
                int bit = __builtin_ctz(m);
                m &= m - 1;
                int cell = unit_cells_from_bit[bit];
                u16 elim = cands[cell] & ~pair;
                if (!elim) continue;
                found = 1;
                while (elim) {
                    int dd = __builtin_ctz(elim);
                    elim &= elim - 1;
                    if (eliminate(cell, dd) == -2) { unsolved = -1; return 1; }
                }
            }
            if (found) return 1;
        }
    }
    return 0;
}

static int hidden_pairs(void) {
    int cells[9];

    for (int r = 0; r < 9; r++) {
        for (int c = 0; c < 9; c++) cells[c] = r * 9 + c;
        u16 masks[9]; for (int d = 0; d < 9; d++) masks[d] = row_mask[d][r];
        if (hidden_pairs_in_masks(masks, cells)) return 1;
    }
    for (int c = 0; c < 9; c++) {
        for (int r = 0; r < 9; r++) cells[r] = r * 9 + c;
        u16 masks[9]; for (int d = 0; d < 9; d++) masks[d] = col_mask[d][c];
        if (hidden_pairs_in_masks(masks, cells)) return 1;
    }
    for (int b = 0; b < 9; b++) {
        for (int bp = 0; bp < 9; bp++) cells[bp] = box_cell[b][bp];
        u16 masks[9]; for (int d = 0; d < 9; d++) masks[d] = box_mask[d][b];
        if (hidden_pairs_in_masks(masks, cells)) return 1;
    }
    return 0;
}

/* ── Technique: Naked triples ─────────────────────────────────────── */

static int naked_triples_in_unit(int cells[9]) {
    for (int i = 0; i < 7; i++) {
        u16 m1 = cands[cells[i]];
        int pc1 = __builtin_popcount(m1);
        if (pc1 < 2 || pc1 > 3) continue;
        for (int j = i + 1; j < 8; j++) {
            u16 m2 = cands[cells[j]];
            int pc2 = __builtin_popcount(m2);
            if (pc2 < 2 || pc2 > 3) continue;
            u16 u12 = m1 | m2;
            if (__builtin_popcount(u12) > 3) continue;
            for (int k = j + 1; k < 9; k++) {
                u16 m3 = cands[cells[k]];
                int pc3 = __builtin_popcount(m3);
                if (pc3 < 2 || pc3 > 3) continue;
                u16 triple = u12 | m3;
                if (__builtin_popcount(triple) != 3) continue;
                for (int x = 0; x < 9; x++) {
                    if (x == i || x == j || x == k) continue;
                    u16 elim = cands[cells[x]] & triple;
                    if (!elim) continue;
                    while (elim) {
                        int dd = __builtin_ctz(elim);
                        elim &= elim - 1;
                        int ns = eliminate(cells[x], dd);
                        if (ns == -2) { unsolved = -1; return 1; }
                        if (ns >= 0) {
                            place(ns, __builtin_ctz(cands[ns]));
                            if (unsolved <= 0) return 1;
                        }
                    }
                    return 1;
                }
            }
        }
    }
    return 0;
}

static int naked_triples(void) {
    int unit[9];
    for (int r = 0; r < 9; r++) {
        for (int c = 0; c < 9; c++) unit[c] = r * 9 + c;
        if (naked_triples_in_unit(unit)) return 1;
    }
    for (int c = 0; c < 9; c++) {
        for (int r = 0; r < 9; r++) unit[r] = r * 9 + c;
        if (naked_triples_in_unit(unit)) return 1;
    }
    for (int b = 0; b < 9; b++) {
        for (int bp = 0; bp < 9; bp++) unit[bp] = box_cell[b][bp];
        if (naked_triples_in_unit(unit)) return 1;
    }
    return 0;
}

/* ── Technique: Hidden triples ────────────────────────────────────── */

static int hidden_triples_in_masks(u16 masks[9], int unit_cells_from_bit[9]) {
    int valid[9], nv = 0;
    for (int d = 0; d < 9; d++) {
        int pc = __builtin_popcount(masks[d]);
        if (pc >= 2 && pc <= 3) valid[nv++] = d;
    }
    if (nv < 3) return 0;

    for (int i = 0; i < nv - 2; i++) {
        u16 m1 = masks[valid[i]];
        for (int j = i + 1; j < nv - 1; j++) {
            u16 u12 = m1 | masks[valid[j]];
            if (__builtin_popcount(u12) > 3) continue;
            for (int k = j + 1; k < nv; k++) {
                u16 cell_bits = u12 | masks[valid[k]];
                if (__builtin_popcount(cell_bits) != 3) continue;
                u16 triple = (1 << valid[i]) | (1 << valid[j]) | (1 << valid[k]);
                int found = 0;
                u16 m = cell_bits;
                while (m) {
                    int bit = __builtin_ctz(m);
                    m &= m - 1;
                    int cell = unit_cells_from_bit[bit];
                    u16 elim = cands[cell] & ~triple;
                    if (!elim) continue;
                    found = 1;
                    while (elim) {
                        int dd = __builtin_ctz(elim);
                        elim &= elim - 1;
                        int ns = eliminate(cell, dd);
                        if (ns == -2) { unsolved = -1; return 1; }
                        if (ns >= 0) {
                            place(ns, __builtin_ctz(cands[ns]));
                            if (unsolved <= 0) return 1;
                        }
                    }
                }
                if (found) return 1;
            }
        }
    }
    return 0;
}

static int hidden_triples(void) {
    int cells[9];

    for (int r = 0; r < 9; r++) {
        for (int c = 0; c < 9; c++) cells[c] = r * 9 + c;
        u16 masks[9]; for (int d = 0; d < 9; d++) masks[d] = row_mask[d][r];
        if (hidden_triples_in_masks(masks, cells)) return 1;
    }
    for (int c = 0; c < 9; c++) {
        for (int r = 0; r < 9; r++) cells[r] = r * 9 + c;
        u16 masks[9]; for (int d = 0; d < 9; d++) masks[d] = col_mask[d][c];
        if (hidden_triples_in_masks(masks, cells)) return 1;
    }
    for (int b = 0; b < 9; b++) {
        for (int bp = 0; bp < 9; bp++) cells[bp] = box_cell[b][bp];
        u16 masks[9]; for (int d = 0; d < 9; d++) masks[d] = box_mask[d][b];
        if (hidden_triples_in_masks(masks, cells)) return 1;
    }
    return 0;
}

/* ── Solve driver ─────────────────────────────────────────────────── */

typedef int (*technique_fn)(void);

static const technique_fn techniques[] = {
    hidden_singles,
    pointing,
    box_line,
    naked_pairs,
    hidden_pairs,
    naked_triples,
    hidden_triples,
};
#define NUM_TECHNIQUES (sizeof(techniques) / sizeof(techniques[0]))

static void solve(void) {
    int progress = 1;
    while (unsolved > 0 && progress) {
        progress = 0;
        for (int t = 0; t < (int)NUM_TECHNIQUES; t++) {
            if (techniques[t]()) {
                progress = 1;
                break;  /* restart from simplest technique */
            }
        }
    }
}

/* ── Main ─────────────────────────────────────────────────────────── */

int main(void) {
    init_tables();

    char line[256];
    while (fgets(line, sizeof(line), stdin)) {
        if (strlen(line) < 81) continue;
        init_puzzle(line);
        solve();
        for (int i = 0; i < 81; i++)
            putchar(grid[i] ? '0' + grid[i] : '.');
        putchar('\n');
    }
    return 0;
}
