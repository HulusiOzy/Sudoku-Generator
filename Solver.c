#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef uint16_t u16;
typedef uint8_t  u8;

static u8 cell_row[81];
static u8 cell_col[81];
static u8 cell_box[81];
static u8 cell_boxpos[81];
static u8 peers[81][20];
static u8 box_cell[9][9];

static void init_tables(void) {
    int i, r, c, p, cc, rr, br, bc, dr, dc, b, bp;

    for (i = 0; i < 81; i++) {
        r = i / 9;
        c = i % 9;
        cell_row[i] = r;
        cell_col[i] = c;
        cell_box[i] = (r / 3) * 3 + c / 3;
        cell_boxpos[i] = (r % 3) * 3 + c % 3;

        p = 0;
        for (cc = 0; cc < 9; cc++)
            if (cc != c) peers[i][p++] = r * 9 + cc;
        for (rr = 0; rr < 9; rr++)
            if (rr != r) peers[i][p++] = rr * 9 + c;
        br = (r / 3) * 3;
        bc = (c / 3) * 3;
        for (dr = 0; dr < 3; dr++)
            for (dc = 0; dc < 3; dc++) {
                rr = br + dr;
                cc = bc + dc;
                if (rr != r && cc != c) peers[i][p++] = rr * 9 + cc;
            }
    }
    for (b = 0; b < 9; b++)
        for (bp = 0; bp < 9; bp++)
            box_cell[b][bp] = (b / 3) * 27 + (bp / 3) * 9 + (b % 3) * 3 + bp % 3;
}

static u8  grid[81];
static u16 cands[81];
static u16 row_mask[9][9];
static u16 col_mask[9][9];
static u16 box_mask[9][9];
static int unsolved;

static inline int eliminate(int i, int d) {
    u16 m, old, rem;

    m = 1 << d;
    old = cands[i];
    if (!(old & m)) return -1;

    rem = old ^ m;
    cands[i] = rem;

    row_mask[d][cell_row[i]] &= ~(1 << cell_col[i]);
    col_mask[d][cell_col[i]] &= ~(1 << cell_row[i]);
    box_mask[d][cell_box[i]] &= ~(1 << cell_boxpos[i]);

    if (!rem) return -2;
    return (!(rem & (rem - 1))) ? i : -1;
}

static void place(int i, int d) {
    int r, c, b, bp, dd;

    r = cell_row[i];
    c = cell_col[i];
    b = cell_box[i];
    bp = cell_boxpos[i];

    for (dd = 0; dd < 9; dd++) {
        row_mask[dd][r] &= ~(1 << c);
        col_mask[dd][c] &= ~(1 << r);
        box_mask[dd][b] &= ~(1 << bp);
    }

    row_mask[d][r] = 0;
    col_mask[d][c] = 0;
    box_mask[d][b] = 0;

    grid[i] = d + 1;
    cands[i] = 0;
    unsolved--;
}

static void update_candidates(void) {
    int changed, i, p, d;

    changed = 1;
    while (changed && unsolved > 0) {
        changed = 0;

        for (i = 0; i < 81; i++) {
            if (!grid[i]) continue;
            d = grid[i] - 1;
            for (p = 0; p < 20; p++) {
                if (eliminate(peers[i][p], d) == -2) { unsolved = -1; return; }
            }
        }

        for (i = 0; i < 81; i++) {
            if (cands[i] && !(cands[i] & (cands[i] - 1))) {
                place(i, __builtin_ctz(cands[i]));
                changed = 1;
            }
        }
    }
}

static void init_puzzle(const char *s) {
    int i, d, u;

    unsolved = 81;
    memset(grid, 0, sizeof(grid));
    for (i = 0; i < 81; i++) cands[i] = 0x1FF;
    for (d = 0; d < 9; d++)
        for (u = 0; u < 9; u++) {
            row_mask[d][u] = 0x1FF;
            col_mask[d][u] = 0x1FF;
            box_mask[d][u] = 0x1FF;
        }
    for (i = 0; i < 81; i++)
        if (s[i] >= '1' && s[i] <= '9')
            place(i, s[i] - '1');
    update_candidates();
}

static int hidden_singles(void) {
    int d, r, c, b;
    u16 m;

    for (d = 0; d < 9; d++) {
        for (r = 0; r < 9; r++) {
            m = row_mask[d][r];
            if (m && !(m & (m - 1))) {
                place(r * 9 + __builtin_ctz(m), d);
                return 1;
            }
        }
        for (c = 0; c < 9; c++) {
            m = col_mask[d][c];
            if (m && !(m & (m - 1))) {
                place(__builtin_ctz(m) * 9 + c, d);
                return 1;
            }
        }
        for (b = 0; b < 9; b++) {
            m = box_mask[d][b];
            if (m && !(m & (m - 1))) {
                place(box_cell[b][__builtin_ctz(m)], d);
                return 1;
            }
        }
    }
    return 0;
}

static int pointing(void) {
    int changed, d, b, br, bc, lr, r, c, cell, lc;
    u16 m;

    changed = 0;
    for (d = 0; d < 9; d++) {
        for (b = 0; b < 9; b++) {
            m = box_mask[d][b];
            if (!m) continue;

            br = (b / 3) * 3;
            bc = (b % 3) * 3;

            if ((m & 0x007) == m || (m & 0x038) == m || (m & 0x1C0) == m) {
                lr = (m & 0x007) ? 0 : (m & 0x038) ? 1 : 2;
                r = br + lr;
                for (c = 0; c < 9; c++) {
                    if (c / 3 == b % 3) continue;
                    cell = r * 9 + c;
                    if (!(cands[cell] & (1 << d))) continue;
                    if (eliminate(cell, d) == -2) { unsolved = -1; return 1; }
                    changed = 1;
                }
            }

            if ((m & 0x049) == m || (m & 0x092) == m || (m & 0x124) == m) {
                lc = (m & 0x049) ? 0 : (m & 0x092) ? 1 : 2;
                c = bc + lc;
                for (r = 0; r < 9; r++) {
                    if (r / 3 == b / 3) continue;
                    cell = r * 9 + c;
                    if (!(cands[cell] & (1 << d))) continue;
                    if (eliminate(cell, d) == -2) { unsolved = -1; return 1; }
                    changed = 1;
                }
            }
        }
    }
    return changed;
}

static int box_line(void) {
    int changed, d, r, c, bc, br, rr, cc, cell;
    u16 m;

    changed = 0;
    for (d = 0; d < 9; d++) {
        for (r = 0; r < 9; r++) {
            m = row_mask[d][r];
            if (!m) continue;
            if (!((m & 0x007) == m || (m & 0x038) == m || (m & 0x1C0) == m)) continue;

            bc = (m & 0x007) ? 0 : (m & 0x038) ? 3 : 6;
            br = (r / 3) * 3;
            for (rr = br; rr < br + 3; rr++) {
                if (rr == r) continue;
                for (cc = bc; cc < bc + 3; cc++) {
                    cell = rr * 9 + cc;
                    if (!(cands[cell] & (1 << d))) continue;
                    if (eliminate(cell, d) == -2) { unsolved = -1; return 1; }
                    changed = 1;
                }
            }
        }

        for (c = 0; c < 9; c++) {
            m = col_mask[d][c];
            if (!m) continue;
            if (!((m & 0x007) == m || (m & 0x038) == m || (m & 0x1C0) == m)) continue;

            br = (m & 0x007) ? 0 : (m & 0x038) ? 3 : 6;
            bc = (c / 3) * 3;
            for (rr = br; rr < br + 3; rr++) {
                for (cc = bc; cc < bc + 3; cc++) {
                    if (cc == c) continue;
                    cell = rr * 9 + cc;
                    if (!(cands[cell] & (1 << d))) continue;
                    if (eliminate(cell, d) == -2) { unsolved = -1; return 1; }
                    changed = 1;
                }
            }
        }
    }
    return changed;
}

static int naked_pairs_in_unit(int cells[9]) {
    int i, j, k, dd;
    u16 m1, elim;

    for (i = 0; i < 8; i++) {
        m1 = cands[cells[i]];
        if (__builtin_popcount(m1) != 2) continue;
        for (j = i + 1; j < 9; j++) {
            if (cands[cells[j]] != m1) continue;
            for (k = 0; k < 9; k++) {
                if (k == i || k == j) continue;
                elim = cands[cells[k]] & m1;
                if (!elim) continue;
                while (elim) {
                    dd = __builtin_ctz(elim);
                    elim &= elim - 1;
                    if (eliminate(cells[k], dd) == -2) { unsolved = -1; return 1; }
                }
                return 1;
            }
        }
    }
    return 0;
}

static int naked_pairs(void) {
    int unit[9], r, c, b, bp;

    for (r = 0; r < 9; r++) {
        for (c = 0; c < 9; c++) unit[c] = r * 9 + c;
        if (naked_pairs_in_unit(unit)) return 1;
    }
    for (c = 0; c < 9; c++) {
        for (r = 0; r < 9; r++) unit[r] = r * 9 + c;
        if (naked_pairs_in_unit(unit)) return 1;
    }
    for (b = 0; b < 9; b++) {
        for (bp = 0; bp < 9; bp++) unit[bp] = box_cell[b][bp];
        if (naked_pairs_in_unit(unit)) return 1;
    }
    return 0;
}

static int hidden_pairs_in_masks(u16 masks[9], int unit_cells_from_bit[9]) {
    int valid[9], nv, d, i, j, found, bit, cell, dd;
    u16 m1, pair, m, elim;

    nv = 0;
    for (d = 0; d < 9; d++)
        if (__builtin_popcount(masks[d]) == 2)
            valid[nv++] = d;

    for (i = 0; i < nv; i++) {
        m1 = masks[valid[i]];
        for (j = i + 1; j < nv; j++) {
            if (masks[valid[j]] != m1) continue;
            pair = (1 << valid[i]) | (1 << valid[j]);
            found = 0;
            m = m1;
            while (m) {
                bit = __builtin_ctz(m);
                m &= m - 1;
                cell = unit_cells_from_bit[bit];
                elim = cands[cell] & ~pair;
                if (!elim) continue;
                found = 1;
                while (elim) {
                    dd = __builtin_ctz(elim);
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
    int cells[9], r, c, b, bp, d;
    u16 masks[9];

    for (r = 0; r < 9; r++) {
        for (c = 0; c < 9; c++) cells[c] = r * 9 + c;
        for (d = 0; d < 9; d++) masks[d] = row_mask[d][r];
        if (hidden_pairs_in_masks(masks, cells)) return 1;
    }
    for (c = 0; c < 9; c++) {
        for (r = 0; r < 9; r++) cells[r] = r * 9 + c;
        for (d = 0; d < 9; d++) masks[d] = col_mask[d][c];
        if (hidden_pairs_in_masks(masks, cells)) return 1;
    }
    for (b = 0; b < 9; b++) {
        for (bp = 0; bp < 9; bp++) cells[bp] = box_cell[b][bp];
        for (d = 0; d < 9; d++) masks[d] = box_mask[d][b];
        if (hidden_pairs_in_masks(masks, cells)) return 1;
    }
    return 0;
}

static int naked_triples_in_unit(int cells[9]) {
    int i, j, k, x, pc1, pc2, pc3, dd;
    u16 m1, m2, m3, u12, triple, elim;

    for (i = 0; i < 7; i++) {
        m1 = cands[cells[i]];
        pc1 = __builtin_popcount(m1);
        if (pc1 < 2 || pc1 > 3) continue;
        for (j = i + 1; j < 8; j++) {
            m2 = cands[cells[j]];
            pc2 = __builtin_popcount(m2);
            if (pc2 < 2 || pc2 > 3) continue;
            u12 = m1 | m2;
            if (__builtin_popcount(u12) > 3) continue;
            for (k = j + 1; k < 9; k++) {
                m3 = cands[cells[k]];
                pc3 = __builtin_popcount(m3);
                if (pc3 < 2 || pc3 > 3) continue;
                triple = u12 | m3;
                if (__builtin_popcount(triple) != 3) continue;
                for (x = 0; x < 9; x++) {
                    if (x == i || x == j || x == k) continue;
                    elim = cands[cells[x]] & triple;
                    if (!elim) continue;
                    while (elim) {
                        dd = __builtin_ctz(elim);
                        elim &= elim - 1;
                        if (eliminate(cells[x], dd) == -2) { unsolved = -1; return 1; }
                    }
                    return 1;
                }
            }
        }
    }
    return 0;
}

static int naked_triples(void) {
    int unit[9], r, c, b, bp;

    for (r = 0; r < 9; r++) {
        for (c = 0; c < 9; c++) unit[c] = r * 9 + c;
        if (naked_triples_in_unit(unit)) return 1;
    }
    for (c = 0; c < 9; c++) {
        for (r = 0; r < 9; r++) unit[r] = r * 9 + c;
        if (naked_triples_in_unit(unit)) return 1;
    }
    for (b = 0; b < 9; b++) {
        for (bp = 0; bp < 9; bp++) unit[bp] = box_cell[b][bp];
        if (naked_triples_in_unit(unit)) return 1;
    }
    return 0;
}

static int hidden_triples_in_masks(u16 masks[9], int unit_cells_from_bit[9]) {
    int valid[9], nv, d, pc, i, j, k, found, bit, cell, dd;
    u16 m1, u12, cell_bits, triple, m, elim;

    nv = 0;
    for (d = 0; d < 9; d++) {
        pc = __builtin_popcount(masks[d]);
        if (pc >= 2 && pc <= 3) valid[nv++] = d;
    }
    if (nv < 3) return 0;

    for (i = 0; i < nv - 2; i++) {
        m1 = masks[valid[i]];
        for (j = i + 1; j < nv - 1; j++) {
            u12 = m1 | masks[valid[j]];
            if (__builtin_popcount(u12) > 3) continue;
            for (k = j + 1; k < nv; k++) {
                cell_bits = u12 | masks[valid[k]];
                if (__builtin_popcount(cell_bits) != 3) continue;
                triple = (1 << valid[i]) | (1 << valid[j]) | (1 << valid[k]);
                found = 0;
                m = cell_bits;
                while (m) {
                    bit = __builtin_ctz(m);
                    m &= m - 1;
                    cell = unit_cells_from_bit[bit];
                    elim = cands[cell] & ~triple;
                    if (!elim) continue;
                    found = 1;
                    while (elim) {
                        dd = __builtin_ctz(elim);
                        elim &= elim - 1;
                        if (eliminate(cell, dd) == -2) { unsolved = -1; return 1; }
                    }
                }
                if (found) return 1;
            }
        }
    }
    return 0;
}

static int hidden_triples(void) {
    int cells[9], r, c, b, bp, d;
    u16 masks[9];

    for (r = 0; r < 9; r++) {
        for (c = 0; c < 9; c++) cells[c] = r * 9 + c;
        for (d = 0; d < 9; d++) masks[d] = row_mask[d][r];
        if (hidden_triples_in_masks(masks, cells)) return 1;
    }
    for (c = 0; c < 9; c++) {
        for (r = 0; r < 9; r++) cells[r] = r * 9 + c;
        for (d = 0; d < 9; d++) masks[d] = col_mask[d][c];
        if (hidden_triples_in_masks(masks, cells)) return 1;
    }
    for (b = 0; b < 9; b++) {
        for (bp = 0; bp < 9; bp++) cells[bp] = box_cell[b][bp];
        for (d = 0; d < 9; d++) masks[d] = box_mask[d][b];
        if (hidden_triples_in_masks(masks, cells)) return 1;
    }
    return 0;
}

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
    int progress, t;

    progress = 1;
    while (unsolved > 0 && progress) {
        progress = 0;
        for (t = 0; t < (int)NUM_TECHNIQUES; t++) {
            if (techniques[t]()) {
                update_candidates();
                if (unsolved <= 0) return;
                progress = 1;
                break;
            }
        }
    }
}

int main(void) {
    char line[256];
    int i;

    init_tables();
    while (fgets(line, sizeof(line), stdin)) {
        if (strlen(line) < 81) continue;
        init_puzzle(line);
        solve();
        for (i = 0; i < 81; i++)
            putchar(grid[i] ? '0' + grid[i] : '.');
        putchar('\n');
    }
    return 0;
}
