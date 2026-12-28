#include "jcz.h"
#include <string.h>

void tables_build(Tables *t) {
    memset(t, 0, sizeof(*t));
    for (uint64_t i = 0; i < 81; i++) {
        uint64_t r = i / 9;
        uint64_t c = i % 9;
        uint64_t band = r / 3;
        uint64_t bpos = i % 27;
        t->jcz_cell_band[i] = (uint8_t)band;
        t->jcz_cell_bpos[i] = (uint8_t)bpos;
        t->jcz_cell_pos[i] = 1u << bpos;
        t->jcz_cell_units[i] = (1u << (6u * band + (r % 3u)))
                             | (1u << (6u * band + 3u + (c / 3u)))
                             | (1u << (18u + c));
    }

    const uint32_t all27 = 0x07ffffffu;
    const uint16_t perms[6] = { 0x111u, 0x0a1u, 0x10au, 0x062u, 0x08cu, 0x054u };

    for (uint64_t m = 0; m < 512; m++) {
        uint8_t occ = 0;
        if (m & 0x007u) occ |= 1u;
        if (m & 0x038u) occ |= 2u;
        if (m & 0x1c0u) occ |= 4u;
        t->jcz_minirow_occ[m] = occ;

        uint32_t exp = 0;
        for (uint64_t i = 0; i < 9; i++) {
            if (m & (1ULL << i)) exp |= (7u << (3u * i));
        }
        t->jcz_expand[m] = exp;
    }

    for (uint64_t s = 0; s < 512; s++) {
        uint16_t su = (uint16_t)s;
        uint16_t closed = 0;
        uint16_t forced = 0x1ffu;
        bool any = false;
        for (int k = 0; k < 6; k++) {
            uint16_t p = perms[k];
            if ((p & su) == p) {
                closed |= p;
                forced &= p;
                any = true;
            }
        }
        uint64_t f_mask = any ? (uint64_t)forced : 0ULL;
        uint64_t cc_mask = (uint64_t)t->jcz_expand[closed & 511u];
        t->jcz_closed_forced[s] = cc_mask | (f_mask << 32);

        uint64_t cs = 0;
        uint32_t cleared = 0;
        for (uint64_t b = 0; b < 3; b++) {
            uint64_t cb = (s >> (3u * b)) & 7u;
            if (cb != 0u && (cb & (cb - 1u)) == 0u) {
                cs |= (0x049ULL << b);
                uint64_t col_j = 3u * b + (uint64_t)__builtin_ctzll(cb);
                cleared |= (0x00040201u << col_j);
            }
        }
        uint64_t nok = (uint64_t)(all27 & ~cleared);
        t->jcz_neigh_col[s] = nok | (cs << 32);
    }

    for (uint64_t pos = 0; pos < 27; pos++) {
        uint64_t r = pos / 9;
        uint64_t bc = (pos % 9) / 3;
        uint32_t row_mask = 0x1ffu << (9u * r);
        uint32_t box_mask = (7u << (3u * bc)) * 0x00040201u;
        t->jcz_same_band_ok[pos] = (all27 & ~(row_mask | box_mask)) | (1u << pos);
    }

    for (uint64_t sel = 0; sel < 64; sel++) {
        uint32_t m = 0;
        for (uint64_t r = 0; r < 3; r++) {
            if (sel & (1ULL << r)) m |= (0x1ffu << (9u * r));
        }
        for (uint64_t b = 0; b < 3; b++) {
            if (sel & (1ULL << (3u + b))) m |= ((7u << (3u * b)) * 0x00040201u);
        }
        t->jcz_rowbox[sel] = m;
    }

    for (uint64_t sb = 0; sb < 27; sb++) {
        uint64_t n1 = (sb + 9u) % 27u;
        uint64_t n2 = (sb + 18u) % 27u;
        t->jcz_neigh_pair[sb] = (uint16_t)(n1 | (n2 << 8));
    }
}

static inline JczState jcz_blank(void) {
    const uint32_t all27 = 0x07ffffffu;
    JczState st;
    for (int i = 0; i < 32; i++) st.poss[i] = all27;
    st.dirty = 0u;
    st.unsolved[0] = all27;
    st.unsolved[1] = all27;
    st.unsolved[2] = all27;
    st.unsolved[3] = 0u;
    st.pairs[0] = st.pairs[1] = st.pairs[2] = st.pairs[3] = 0u;
    return st;
}

static inline JczState jcz_build_state(
    const Tables *restrict t,
    const uint32_t unit_mask[16],
    const uint32_t clue_bits[32],
    const uint32_t clue_cells[4]
) {
    const uint32_t all27 = 0x07ffffffu;
    JczState st;
    for (int i = 27; i < 32; i++) st.poss[i] = 0u;
    for (uint64_t d = 0; d < 9; d++) {
        uint32_t um = unit_mask[d];
        uint32_t cs = um >> 18;
        uint32_t colspread = cs | (cs << 9) | (cs << 18);
        for (uint64_t b = 0; b < 3; b++) {
            uint64_t sel = (um >> (6u * b)) & 63u;
            uint32_t elim = t->jcz_rowbox[sel] | colspread;
            uint64_t sb = b * 9u + d;
            st.poss[sb] = (all27 & (~elim) & (~clue_cells[b])) | clue_bits[sb];
        }
    }
    st.dirty = 0x07ffffffu;
    st.unsolved[0] = all27 & ~clue_cells[0];
    st.unsolved[1] = all27 & ~clue_cells[1];
    st.unsolved[2] = all27 & ~clue_cells[2];
    st.unsolved[3] = 0u;
    st.pairs[0] = st.pairs[1] = st.pairs[2] = st.pairs[3] = 0u;
    return st;
}

static inline void jcz_clue_cells_from_bits(const uint32_t clue_bits[32], uint32_t clue_cells[4]) {
    for (uint64_t b = 0; b < 3; b++) {
        uint64_t base = b * 9u;
        uint32_t cc = 0u;
        for (uint64_t d = 0; d < 9; d++) cc |= clue_bits[base + d];
        clue_cells[b] = cc;
    }
    clue_cells[3] = 0u;
}

static void jcz_extract(const JczState *st, uint8_t out[81]) {
    memset(out, 0, 81);
    for (uint64_t band = 0; band < 3; band++) {
        uint64_t base_sb = band * 9u;
        uint64_t base_cell = band * 27u;
        for (uint64_t d = 0; d < 9; d++) {
            uint32_t m = st->poss[base_sb + d];
            uint8_t dig = (uint8_t)(d + 1u);
            while (m != 0u) {
                uint64_t p = (uint64_t)__builtin_ctz(m);
                m &= m - 1u;
                out[base_cell + p] = dig;
            }
        }
    }
}

static bool jcz_init_from_grid(const Tables *restrict t, const uint8_t grid[81], JczState *restrict out_st) {
    uint32_t unit_mask[16] = {0};
    uint32_t clue_bits[32] = {0};

    __m256i lo_b = _mm256_set1_epi8(0);
    __m256i hi_b = _mm256_set1_epi8(10);
    __m256i va = _mm256_loadu_si256((const __m256i *)(grid + 0));
    __m256i vb = _mm256_loadu_si256((const __m256i *)(grid + 32));
    __m256i vc = _mm256_loadu_si256((const __m256i *)(grid + 49));
    uint32_t ma = (uint32_t)_mm256_movemask_epi8(_mm256_and_si256(_mm256_cmpgt_epi8(va, lo_b), _mm256_cmpgt_epi8(hi_b, va)));
    uint32_t mb = (uint32_t)_mm256_movemask_epi8(_mm256_and_si256(_mm256_cmpgt_epi8(vb, lo_b), _mm256_cmpgt_epi8(hi_b, vb)));
    uint32_t mc = (uint32_t)_mm256_movemask_epi8(_mm256_and_si256(_mm256_cmpgt_epi8(vc, lo_b), _mm256_cmpgt_epi8(hi_b, vc)));
    uint64_t mlo = (uint64_t)ma | ((uint64_t)mb << 32);
    uint32_t mhi = (mc >> 15) & 0x1ffffu;
    uint32_t n_clues = (uint32_t)__builtin_popcountll(mlo) + (uint32_t)__builtin_popcount(mhi);

    while (mlo != 0ULL) {
        uint64_t i = (uint64_t)__builtin_ctzll(mlo);
        mlo &= mlo - 1ULL;
        uint64_t d = (uint64_t)(grid[i] - 1u);
        unit_mask[d] |= t->jcz_cell_units[i];
        uint64_t slot = (uint64_t)t->jcz_cell_band[i] * 9u + d;
        clue_bits[slot] |= t->jcz_cell_pos[i];
    }
    while (mhi != 0u) {
        uint64_t off = (uint64_t)__builtin_ctz(mhi);
        mhi &= mhi - 1u;
        uint64_t i = 64u + off;
        uint64_t d = (uint64_t)(grid[i] - 1u);
        unit_mask[d] |= t->jcz_cell_units[i];
        uint64_t slot = (uint64_t)t->jcz_cell_band[i] * 9u + d;
        clue_bits[slot] |= t->jcz_cell_pos[i];
    }

    uint32_t unit_bits = 0u;
    for (int d = 0; d < 9; d++) unit_bits += (uint32_t)__builtin_popcount(unit_mask[d]);
    if (unit_bits != 3u * n_clues) return false;

    uint32_t clue_cells[4];
    jcz_clue_cells_from_bits(clue_bits, clue_cells);
    *out_st = jcz_build_state(t, unit_mask, clue_bits, clue_cells);
    return true;
}

static JczState jcz_init_subset(const Tables *restrict t, const uint8_t grid[81], const uint8_t pos[128], uint64_t start, uint64_t end) {
    uint32_t unit_mask[16] = {0};
    uint32_t clue_bits[32] = {0};
    for (uint64_t k = start; k < end; k++) {
        uint64_t i = pos[k];
        uint8_t v = grid[i];
        if (v >= 1u && v <= 9u) {
            uint64_t d = (uint64_t)(v - 1u);
            unit_mask[d] |= t->jcz_cell_units[i];
            uint64_t slot = (uint64_t)t->jcz_cell_band[i] * 9u + d;
            clue_bits[slot] |= t->jcz_cell_pos[i];
        }
    }
    uint32_t clue_cells[4];
    jcz_clue_cells_from_bits(clue_bits, clue_cells);
    return jcz_build_state(t, unit_mask, clue_bits, clue_cells);
}

static bool jcz_apply_subset_onto(const Tables *restrict t, JczState *restrict st, const uint8_t grid[81], const uint8_t pos[128], uint64_t start, uint64_t end) {
    uint32_t d_mask = st->dirty;
    for (uint64_t k = start; k < end; k++) {
        uint64_t i = pos[k];
        uint8_t v = grid[i];
        if (v >= 1u && v <= 9u) {
            uint64_t band = t->jcz_cell_band[i];
            uint32_t bit = t->jcz_cell_pos[i];
            if (st->unsolved[band] & bit) {
                uint64_t bpos = t->jcz_cell_bpos[i];
                uint64_t sb = band * 9u + (uint64_t)(v - 1u);
                st->poss[sb] &= t->jcz_same_band_ok[bpos];
                d_mask |= (1u << sb);
            }
        }
    }
    st->dirty = d_mask;
    if (d_mask == 0u) return true;
    return jcz_full_update(t, st);
}

static uint32_t jcz_count_rec(const Tables *restrict t, JczState *restrict st, uint32_t limit) {
    if (jcz_is_solved(st)) return 1u;

    for (uint64_t band = 0; band < 3; band++) {
        uint32_t pr = st->pairs[band];
        if (pr == 0u) continue;
        uint64_t bpos = (uint64_t)__builtin_ctz(pr);
        uint32_t bit = 1u << bpos;
        uint64_t base = band * 9u;
        uint32_t cands = jcz_cell_cands(st, band, bit);
        if (cands == 0u) return 0u;
        uint64_t d1 = (uint64_t)__builtin_ctz(cands);
        uint64_t sb1 = base + d1;
        uint32_t total = 0u;
        JczState next = *st;
        next.poss[sb1] &= t->jcz_same_band_ok[bpos];
        next.dirty |= (1u << sb1);
        if (jcz_full_update(t, &next)) {
            total += jcz_count_rec(t, &next, limit - total);
            if (total >= limit) return total;
        }
        uint32_t rem = cands & (cands - 1u);
        if (rem == 0u) return total;
        uint64_t d2 = (uint64_t)__builtin_ctz(rem);
        uint64_t sb2 = base + d2;
        st->poss[sb1] &= ~bit;
        st->poss[sb2] &= t->jcz_same_band_ok[bpos];
        st->dirty |= (1u << sb1) | (1u << sb2);
        if (jcz_full_update(t, st)) {
            total += jcz_count_rec(t, st, limit - total);
        }
        return total;
    }

    uint64_t best_band = 3, best_pos = 0;
    uint32_t best_cands = 0, best_cnt = 10;
    for (uint64_t band = 0; band < 3; band++) {
        uint32_t u = st->unsolved[band];
        if (u == 0u) continue;
        uint64_t bpos = (uint64_t)__builtin_ctz(u);
        uint32_t cands = jcz_cell_cands(st, band, 1u << bpos);
        uint32_t cnt = (uint32_t)__builtin_popcount(cands);
        if (cnt < best_cnt) {
            best_cnt = cnt; best_band = band; best_pos = bpos; best_cands = cands;
            if (cnt <= 3u) break;
        }
    }
    if (best_band >= 3u) return 1u;

    uint32_t bit = 1u << best_pos;
    uint64_t base = best_band * 9u;
    uint32_t total = 0u;
    uint32_t rem = best_cands;
    while (rem != 0u) {
        uint64_t d = (uint64_t)__builtin_ctz(rem);
        rem &= rem - 1u;
        uint64_t sb = base + d;
        if (rem == 0u) {
            st->poss[sb] &= t->jcz_same_band_ok[best_pos];
            st->dirty |= (1u << sb);
            if (jcz_full_update(t, st)) {
                total += jcz_count_rec(t, st, limit - total);
            }
            return total;
        }
        JczState next = *st;
        next.poss[sb] &= t->jcz_same_band_ok[best_pos];
        next.dirty |= (1u << sb);
        if (jcz_full_update(t, &next)) {
            total += jcz_count_rec(t, &next, limit - total);
            if (total >= limit) return total;
        }
        st->poss[sb] &= ~bit;
        st->dirty |= (1u << sb);
    }
    return total;
}

static bool jcz_solve_one(const Tables *restrict t, JczState *restrict st) {
    if (jcz_is_solved(st)) return true;

    for (uint64_t band = 0; band < 3; band++) {
        uint32_t pr = st->pairs[band];
        if (pr == 0u) continue;
        uint64_t bpos = (uint64_t)__builtin_ctz(pr);
        uint32_t bit = 1u << bpos;
        uint64_t base = band * 9u;
        uint32_t cands = jcz_cell_cands(st, band, bit);
        if (cands == 0u) return false;
        uint64_t d1 = (uint64_t)__builtin_ctz(cands);
        uint64_t sb1 = base + d1;
        JczState next = *st;
        next.poss[sb1] &= t->jcz_same_band_ok[bpos];
        next.dirty |= (1u << sb1);
        if (jcz_full_update(t, &next) && jcz_solve_one(t, &next)) {
            *st = next;
            return true;
        }
        uint32_t rem = cands & (cands - 1u);
        if (rem == 0u) return false;
        uint64_t d2 = (uint64_t)__builtin_ctz(rem);
        uint64_t sb2 = base + d2;
        st->poss[sb1] &= ~bit;
        st->poss[sb2] &= t->jcz_same_band_ok[bpos];
        st->dirty |= (1u << sb1) | (1u << sb2);
        return jcz_full_update(t, st) && jcz_solve_one(t, st);
    }

    uint64_t best_band = 3, best_pos = 0;
    uint32_t best_cands = 0, best_cnt = 10;
    for (uint64_t band = 0; band < 3; band++) {
        uint32_t u = st->unsolved[band];
        if (u == 0u) continue;
        uint64_t bpos = (uint64_t)__builtin_ctz(u);
        uint32_t cands = jcz_cell_cands(st, band, 1u << bpos);
        uint32_t cnt = (uint32_t)__builtin_popcount(cands);
        if (cnt < best_cnt) {
            best_cnt = cnt; best_band = band; best_pos = bpos; best_cands = cands;
            if (cnt <= 3u) break;
        }
    }
    if (best_band >= 3u) return true;

    uint32_t bit = 1u << best_pos;
    uint64_t base = best_band * 9u;
    uint32_t rem = best_cands;
    while (rem != 0u) {
        uint64_t d = (uint64_t)__builtin_ctz(rem);
        rem &= rem - 1u;
        uint64_t sb = base + d;
        if (rem == 0u) {
            st->poss[sb] &= t->jcz_same_band_ok[best_pos];
            st->dirty |= (1u << sb);
            return jcz_full_update(t, st) && jcz_solve_one(t, st);
        }
        JczState next = *st;
        next.poss[sb] &= t->jcz_same_band_ok[best_pos];
        next.dirty |= (1u << sb);
        if (jcz_full_update(t, &next) && jcz_solve_one(t, &next)) {
            *st = next;
            return true;
        }
        st->poss[sb] &= ~bit;
        st->dirty |= (1u << sb);
    }
    return false;
}

static bool jcz_find_alt_guided(const Tables *restrict t, JczState *restrict st, const uint8_t full[81]) {
    if (jcz_is_solved(st)) return true;

    for (uint64_t band = 0; band < 3; band++) {
        uint32_t pr = st->pairs[band];
        if (pr == 0u) continue;
        uint64_t bpos = (uint64_t)__builtin_ctz(pr);
        uint32_t bit = 1u << bpos;
        uint64_t base = band * 9u;
        uint32_t cands = jcz_cell_cands(st, band, bit);
        if (cands == 0u) return false;
        uint64_t cell = band * 27u + bpos;
        uint64_t fd = (uint64_t)(full[cell] - 1u);
        uint32_t fbit = 1u << fd;
        uint64_t d1;
        uint32_t rem;
        if (cands & fbit) {
            d1 = fd;
            rem = cands ^ fbit;
        } else {
            d1 = (uint64_t)__builtin_ctz(cands);
            rem = cands & (cands - 1u);
        }
        uint64_t sb1 = base + d1;
        JczState next = *st;
        next.poss[sb1] &= t->jcz_same_band_ok[bpos];
        next.dirty |= (1u << sb1);
        if (jcz_full_update(t, &next) && jcz_find_alt_guided(t, &next, full)) {
            *st = next;
            return true;
        }
        if (rem == 0u) return false;
        uint64_t d2 = (uint64_t)__builtin_ctz(rem);
        uint64_t sb2 = base + d2;
        st->poss[sb1] &= ~bit;
        st->poss[sb2] &= t->jcz_same_band_ok[bpos];
        st->dirty |= (1u << sb1) | (1u << sb2);
        return jcz_full_update(t, st) && jcz_find_alt_guided(t, st, full);
    }

    uint64_t best_band = 3, best_pos = 0;
    uint32_t best_cands = 0, best_cnt = 10;
    for (uint64_t band = 0; band < 3; band++) {
        uint32_t u = st->unsolved[band];
        if (u == 0u) continue;
        uint64_t bpos = (uint64_t)__builtin_ctz(u);
        uint32_t cands = jcz_cell_cands(st, band, 1u << bpos);
        uint32_t cnt = (uint32_t)__builtin_popcount(cands);
        if (cnt < best_cnt) {
            best_cnt = cnt; best_band = band; best_pos = bpos; best_cands = cands;
            if (cnt <= 3u) break;
        }
    }
    if (best_band >= 3u) return true;

    uint32_t bit = 1u << best_pos;
    uint64_t base = best_band * 9u;
    uint32_t rem = best_cands;
    uint64_t cell = best_band * 27u + best_pos;
    uint64_t fd = (uint64_t)(full[cell] - 1u);
    uint32_t fbit = 1u << fd;
    if (rem & fbit) {
        rem ^= fbit;
        uint64_t fsb = base + fd;
        JczState next = *st;
        next.poss[fsb] &= t->jcz_same_band_ok[best_pos];
        next.dirty |= (1u << fsb);
        if (jcz_full_update(t, &next) && jcz_find_alt_guided(t, &next, full)) {
            *st = next;
            return true;
        }
        st->poss[fsb] &= ~bit;
        st->dirty |= (1u << fsb);
    }
    while (rem != 0u) {
        uint64_t d = (uint64_t)__builtin_ctz(rem);
        rem &= rem - 1u;
        uint64_t sb = base + d;
        if (rem == 0u) {
            st->poss[sb] &= t->jcz_same_band_ok[best_pos];
            st->dirty |= (1u << sb);
            return jcz_full_update(t, st) && jcz_find_alt_guided(t, st, full);
        }
        JczState next = *st;
        next.poss[sb] &= t->jcz_same_band_ok[best_pos];
        next.dirty |= (1u << sb);
        if (jcz_full_update(t, &next) && jcz_find_alt_guided(t, &next, full)) {
            *st = next;
            return true;
        }
        st->poss[sb] &= ~bit;
        st->dirty |= (1u << sb);
    }
    return false;
}

static bool jcz_has_alt_fast(const Tables *restrict t, JczState *restrict st, const uint8_t full[81]) {
    while (!jcz_is_solved(st)) {
        uint64_t best_band = 3, best_pos = 0;
        uint32_t best_cands = 0;
        for (uint64_t band = 0; band < 3; band++) {
            uint32_t pr = st->pairs[band];
            if (pr != 0u) {
                best_band = band;
                best_pos = (uint64_t)__builtin_ctz(pr);
                best_cands = jcz_cell_cands(st, band, 1u << best_pos);
                break;
            }
        }
        if (best_band >= 3u) {
            uint32_t best_cnt = 10;
            for (uint64_t band = 0; band < 3; band++) {
                uint32_t u = st->unsolved[band];
                if (u == 0u) continue;
                uint64_t bpos = (uint64_t)__builtin_ctz(u);
                uint32_t cands = jcz_cell_cands(st, band, 1u << bpos);
                uint32_t cnt = (uint32_t)__builtin_popcount(cands);
                if (cnt < best_cnt) {
                    best_cnt = cnt; best_band = band; best_pos = bpos; best_cands = cands;
                    if (cnt <= 3u) break;
                }
            }
        }
        if (best_band >= 3u) return false;

        uint64_t cell = best_band * 27u + best_pos;
        uint64_t orig_d = (uint64_t)(full[cell] - 1u);
        uint32_t bit = 1u << best_pos;
        uint64_t base = best_band * 9u;
        uint32_t alts = best_cands & ~(1u << orig_d);

        while (alts != 0u) {
            uint64_t d = (uint64_t)__builtin_ctz(alts);
            alts &= alts - 1u;
            uint64_t sb = base + d;
            JczState next = *st;
            next.poss[sb] &= t->jcz_same_band_ok[best_pos];
            next.dirty |= (1u << sb);
            if (jcz_full_update(t, &next) && jcz_find_alt_guided(t, &next, full)) {
                *st = next;
                return true;
            }
            st->poss[sb] &= ~bit;
            st->dirty |= (1u << sb);
        }

        uint64_t orig_sb = base + orig_d;
        st->poss[orig_sb] &= t->jcz_same_band_ok[best_pos];
        st->dirty |= (1u << orig_sb);
        if (!jcz_full_update(t, st)) return false;
    }
    return false;
}

typedef struct {
    uint64_t ua_lo[64];
    uint64_t ua_hi[64];
    uint64_t cell_ua[128];
    uint64_t count;
} UaPool;

static inline void ua_add(UaPool *pool, uint64_t lo, uint64_t hi) {
    if (pool->count >= 64u) return;
    uint64_t idx = pool->count++;
    pool->ua_lo[idx] = lo;
    pool->ua_hi[idx] = hi;
}

static uint64_t jcz_harvest_witness(const JczState *st, const uint32_t full_poss[32], const uint8_t rank[128], UaPool *ua) {
    const uint32_t all27 = 0x07ffffffu;
    uint32_t same0 = 0, same1 = 0, same2 = 0;
    for (int d = 0; d < 9; d++) {
        same0 |= st->poss[d] & full_poss[d];
        same1 |= st->poss[9 + d] & full_poss[9 + d];
        same2 |= st->poss[18 + d] & full_poss[18 + d];
    }
    uint32_t diff0 = all27 ^ same0;
    uint32_t diff1 = all27 ^ same1;
    uint32_t diff2 = all27 ^ same2;
    uint64_t ulo = (uint64_t)diff0 | ((uint64_t)diff1 << 27) | ((uint64_t)diff2 << 54);
    uint64_t uhi = ((uint64_t)diff2 >> 10) & 0x1ffffULL;
    ua_add(ua, ulo, uhi);
    uint64_t mr = 0;
    uint64_t ml = ulo;
    while (ml) {
        uint64_t c = (uint64_t)__builtin_ctzll(ml);
        ml &= ml - 1ULL;
        if (rank[c] > mr) mr = rank[c];
    }
    uint64_t mh = uhi;
    while (mh) {
        uint64_t c = 64u + (uint64_t)__builtin_ctzll(mh);
        mh &= mh - 1ULL;
        if (rank[c] > mr) mr = rank[c];
    }
    return mr;
}

static void ua_finalize(UaPool *pool, uint64_t alive_lo, uint64_t alive_hi, uint64_t *klo, uint64_t *khi) {
    uint64_t cnt = pool->count;
    for (uint64_t u = 0; u < cnt; u++) {
        uint64_t rlo = pool->ua_lo[u] & alive_lo;
        uint64_t rhi = pool->ua_hi[u] & alive_hi;
        if (__builtin_popcountll(rlo) + __builtin_popcountll(rhi) == 1) {
            *klo |= rlo;
            *khi |= rhi;
        }
    }
    uint64_t w = 0;
    for (uint64_t u = 0; u < cnt; u++) {
        uint64_t ulo = pool->ua_lo[u];
        uint64_t uhi = pool->ua_hi[u];
        if ((ulo & *klo) | (uhi & *khi)) continue;
        uint64_t rlo = ulo & alive_lo;
        uint64_t rhi = uhi & alive_hi;
        pool->ua_lo[w] = rlo;
        pool->ua_hi[w] = rhi;
        uint64_t ubit = 1ULL << w;
        uint64_t ml = rlo;
        while (ml) {
            uint64_t c = (uint64_t)__builtin_ctzll(ml);
            ml &= ml - 1ULL;
            pool->cell_ua[c] |= ubit;
        }
        uint64_t mh = rhi;
        while (mh) {
            uint64_t c = 64u + (uint64_t)__builtin_ctzll(mh);
            mh &= mh - 1ULL;
            pool->cell_ua[c] |= ubit;
        }
        w++;
    }
    pool->count = w;
}

static inline bool ua_breaks_any_for_cell(const UaPool *pool, uint64_t cell, uint64_t without_lo, uint64_t without_hi) {
    uint64_t m = pool->cell_ua[cell];
    while (m) {
        uint64_t u = (uint64_t)__builtin_ctzll(m);
        m &= m - 1ULL;
        if (((pool->ua_lo[u] & without_lo) | (pool->ua_hi[u] & without_hi)) == 0ULL) return true;
    }
    return false;
}

static uint64_t build_ua_pool(const uint8_t full[81], const uint8_t rank[128], UaPool *pool) {
    memset(pool, 0, sizeof(*pool));
    uint64_t min_max_rank = 64u;
    const uint64_t pair_a[3] = {0, 0, 1};
    const uint64_t pair_b[3] = {1, 2, 2};

    for (uint64_t band = 0; band < 3; band++) {
        uint64_t rb = band * 3u;
        for (int pi = 0; pi < 3; pi++) {
            uint64_t r1 = rb + pair_a[pi];
            uint64_t r2 = rb + pair_b[pi];
            uint8_t col_of_d[16];
            for (uint64_t c = 0; c < 9; c++) col_of_d[full[r1 * 9u + c] - 1u] = (uint8_t)c;
            uint16_t vis = 0;
            for (uint64_t sc = 0; sc < 9; sc++) {
                if (vis & (1u << sc)) continue;
                uint64_t cur = sc, lo = 0, hi = 0, clen = 0, mr = 0;
                for (;;) {
                    vis |= (uint16_t)(1u << cur);
                    uint64_t c1 = r1 * 9u + cur;
                    uint64_t c2 = r2 * 9u + cur;
                    if (c1 < 64u) lo |= 1ULL << c1; else hi |= 1ULL << (c1 - 64u);
                    if (c2 < 64u) lo |= 1ULL << c2; else hi |= 1ULL << (c2 - 64u);
                    if (rank[c1] > mr) mr = rank[c1];
                    if (rank[c2] > mr) mr = rank[c2];
                    clen++;
                    cur = col_of_d[full[c2] - 1u];
                    if (cur == sc || clen >= 9u) break;
                }
                if (mr < min_max_rank) min_max_rank = mr;
                if (clen <= 4u) ua_add(pool, lo, hi);
            }
        }
    }

    for (uint64_t stack = 0; stack < 3; stack++) {
        uint64_t cb = stack * 3u;
        for (int pi = 0; pi < 3; pi++) {
            uint64_t c1 = cb + pair_a[pi];
            uint64_t c2 = cb + pair_b[pi];
            uint8_t row_of_d[16];
            for (uint64_t r = 0; r < 9; r++) row_of_d[full[r * 9u + c1] - 1u] = (uint8_t)r;
            uint16_t vis = 0;
            for (uint64_t sr = 0; sr < 9; sr++) {
                if (vis & (1u << sr)) continue;
                uint64_t cur = sr, lo = 0, hi = 0, clen = 0, mr = 0;
                for (;;) {
                    vis |= (uint16_t)(1u << cur);
                    uint64_t i1 = cur * 9u + c1;
                    uint64_t i2 = cur * 9u + c2;
                    if (i1 < 64u) lo |= 1ULL << i1; else hi |= 1ULL << (i1 - 64u);
                    if (i2 < 64u) lo |= 1ULL << i2; else hi |= 1ULL << (i2 - 64u);
                    if (rank[i1] > mr) mr = rank[i1];
                    if (rank[i2] > mr) mr = rank[i2];
                    clen++;
                    cur = row_of_d[full[i2] - 1u];
                    if (cur == sr || clen >= 9u) break;
                }
                if (mr < min_max_rank) min_max_rank = mr;
                if (clen <= 4u) ua_add(pool, lo, hi);
            }
        }
    }
    return min_max_rank;
}

static bool jcz_fill_rand(const Tables *restrict t, JczState *restrict st, Rng *restrict rng) {
    if (jcz_is_solved(st)) return true;

    uint64_t best_band = 3, best_pos = 0;
    uint32_t best_cands = 0;
    for (uint64_t band = 0; band < 3; band++) {
        uint32_t pr = st->pairs[band];
        if (pr != 0u) {
            best_band = band;
            best_pos = (uint64_t)__builtin_ctz(pr);
            best_cands = jcz_cell_cands(st, band, 1u << best_pos);
            break;
        }
    }
    if (best_band >= 3u) {
        uint32_t best_cnt = 10;
        for (uint64_t band = 0; band < 3; band++) {
            uint32_t u = st->unsolved[band];
            if (u == 0u) continue;
            uint64_t bpos = (uint64_t)__builtin_ctz(u);
            uint32_t cands = jcz_cell_cands(st, band, 1u << bpos);
            uint32_t cnt = (uint32_t)__builtin_popcount(cands);
            if (cnt < best_cnt) {
                best_cnt = cnt; best_band = band; best_pos = bpos; best_cands = cands;
                if (cnt <= 3u) break;
            }
        }
    }
    if (best_band >= 3u) return true;

    uint64_t base = best_band * 9u;
    uint8_t digs[16];
    uint64_t n = 0;
    uint32_t rem = best_cands;
    while (rem) {
        digs[n++] = (uint8_t)__builtin_ctz(rem);
        rem &= rem - 1u;
    }
    for (uint64_t k = n; k > 1; ) {
        k--;
        uint64_t j = rng_next_bound(rng, k + 1u);
        uint8_t tmp = digs[k]; digs[k] = digs[j]; digs[j] = tmp;
    }
    for (uint64_t i = 0; i < n; i++) {
        uint64_t sb = base + digs[i];
        JczState next = *st;
        next.poss[sb] &= t->jcz_same_band_ok[best_pos];
        next.dirty |= (1u << sb);
        if (jcz_full_update(t, &next) && jcz_fill_rand(t, &next, rng)) {
            *st = next;
            return true;
        }
    }
    return false;
}

void generate_full(const Tables *t, Rng *rng, uint8_t out_full[81]) {
    uint32_t unit_mask[16] = {0};
    uint32_t clue_bits[32] = {0};
    static const uint8_t diag_cells[3][9] = {
        {0, 1, 2, 9, 10, 11, 18, 19, 20},
        {30, 31, 32, 39, 40, 41, 48, 49, 50},
        {60, 61, 62, 69, 70, 71, 78, 79, 80}
    };
    for (uint64_t di = 0; di < 3; di++) {
        uint8_t perm[9] = {0, 1, 2, 3, 4, 5, 6, 7, 8};
        for (uint64_t k = 9; k > 1; ) {
            k--;
            uint64_t j = rng_next_bound(rng, k + 1u);
            uint8_t tmp = perm[k]; perm[k] = perm[j]; perm[j] = tmp;
        }
        uint64_t b_base = di * 9u;
        for (int idx = 0; idx < 9; idx++) {
            uint64_t cell = diag_cells[di][idx];
            uint64_t d = perm[idx];
            unit_mask[d] |= t->jcz_cell_units[cell];
            clue_bits[b_base + d] |= t->jcz_cell_pos[cell];
        }
    }
    const uint32_t clue_cells[4] = { 0x001c0e07u, 0x00e07038u, 0x070381c0u, 0u };
    JczState st = jcz_build_state(t, unit_mask, clue_bits, clue_cells);
    jcz_full_update(t, &st);
    jcz_fill_rand(t, &st, rng);
    jcz_extract(&st, out_full);
}

static void minimize_range(
    const Tables *restrict t,
    JczState *restrict base,
    uint8_t puzzle[81],
    uint64_t *restrict alive_lo,
    uint64_t *restrict alive_hi,
    uint8_t pos[128],
    const uint8_t full[81],
    const UaPool *restrict ua,
    uint64_t l,
    uint64_t r,
    uint64_t *restrict clues
) {
    if (l >= r) return;
    if (jcz_is_solved(base)) {
        for (uint64_t k = l; k < r; k++) {
            uint64_t c = pos[k];
            puzzle[c] = 0u;
            if (c < 64u) *alive_lo &= ~(1ULL << c); else *alive_hi &= ~(1ULL << (c - 64u));
            (*clues)--;
        }
        return;
    }
    if (l + 1u == r) {
        uint64_t cell = pos[l];
        uint64_t band = t->jcz_cell_band[cell];
        uint32_t bit = t->jcz_cell_pos[cell];
        if ((base->unsolved[band] & bit) == 0u) {
            puzzle[cell] = 0u;
            if (cell < 64u) *alive_lo &= ~(1ULL << cell); else *alive_hi &= ~(1ULL << (cell - 64u));
            (*clues)--;
            return;
        }
        uint64_t wlo = (cell < 64u) ? (*alive_lo & ~(1ULL << cell)) : *alive_lo;
        uint64_t whi = (cell < 64u) ? *alive_hi : (*alive_hi & ~(1ULL << (cell - 64u)));
        if (ua_breaks_any_for_cell(ua, cell, wlo, whi)) return;

        uint64_t orig_d = (uint64_t)(puzzle[cell] - 1u);
        uint64_t sb = band * 9u + orig_d;
        base->poss[sb] &= ~bit;
        base->dirty |= (1u << sb);
        bool alt_found = jcz_full_update(t, base) && jcz_find_alt_guided(t, base, full);
        if (!alt_found) {
            puzzle[cell] = 0u;
            *alive_lo = wlo;
            *alive_hi = whi;
            (*clues)--;
        }
        return;
    }

    uint64_t nl = l;
    for (;;) {
        bool added = false, dropped = false;
        for (uint64_t i = nl; i < r; i++) {
            uint64_t cell = pos[i];
            uint64_t band = t->jcz_cell_band[cell];
            uint32_t bit = t->jcz_cell_pos[cell];
            if ((base->unsolved[band] & bit) == 0u) {
                puzzle[cell] = 0u;
                if (cell < 64u) *alive_lo &= ~(1ULL << cell); else *alive_hi &= ~(1ULL << (cell - 64u));
                (*clues)--;
                dropped = true;
                uint8_t tmp = pos[nl]; pos[nl] = pos[i]; pos[i] = tmp;
                nl++;
                continue;
            }
            uint64_t wlo = (cell < 64u) ? (*alive_lo & ~(1ULL << cell)) : *alive_lo;
            uint64_t whi = (cell < 64u) ? *alive_hi : (*alive_hi & ~(1ULL << (cell - 64u)));
            if (ua_breaks_any_for_cell(ua, cell, wlo, whi)) {
                uint64_t d = (uint64_t)(full[cell] - 1u);
                uint64_t bpos = t->jcz_cell_bpos[cell];
                uint64_t sb = band * 9u + d;
                base->poss[sb] &= t->jcz_same_band_ok[bpos];
                base->dirty |= (1u << sb);
                added = true;
                uint8_t tmp = pos[nl]; pos[nl] = pos[i]; pos[i] = tmp;
                nl++;
                continue;
            }
        }
        if (added) {
            jcz_full_update(t, base);
            if (jcz_is_solved(base)) {
                for (uint64_t k = nl; k < r; k++) {
                    uint64_t c = pos[k];
                    puzzle[c] = 0u;
                    if (c < 64u) *alive_lo &= ~(1ULL << c); else *alive_hi &= ~(1ULL << (c - 64u));
                    (*clues)--;
                }
                return;
            }
            if (nl >= r) return;
            continue;
        }
        if (!dropped || nl >= r) break;
    }
    if (nl >= r) return;
    if (nl + 1u == r) {
        minimize_range(t, base, puzzle, alive_lo, alive_hi, pos, full, ua, nl, r, clues);
        return;
    }

    uint64_t mid = (nl + r) / 2u;
    JczState left_base = *base;
    jcz_apply_subset_onto(t, &left_base, puzzle, pos, mid, r);
    uint64_t before_clues = *clues;
    minimize_range(t, &left_base, puzzle, alive_lo, alive_hi, pos, full, ua, nl, mid, clues);

    if (before_clues - *clues < mid - nl) {
        jcz_apply_subset_onto(t, base, puzzle, pos, nl, mid);
    }
    minimize_range(t, base, puzzle, alive_lo, alive_hi, pos, full, ua, mid, r, clues);
}

uint64_t create_minimal_puzzle(const Tables *t, const uint8_t full[81], Rng *rng, uint8_t puzzle[81]) {
    memcpy(puzzle, full, 81);
    uint8_t pos[128] = {0}, rank[128] = {0};
    for (uint64_t i = 0; i < 81; i++) pos[i] = (uint8_t)i;
    for (uint64_t k = 81; k > 1; ) {
        k--;
        uint64_t j = rng_next_bound(rng, k + 1u);
        uint8_t tmp = pos[k]; pos[k] = pos[j]; pos[j] = tmp;
    }
    for (uint64_t i = 0; i < 81; i++) rank[pos[i]] = (uint8_t)i;

    UaPool ua;
    uint64_t init_hi = build_ua_pool(full, rank, &ua);

    uint32_t full_poss[32] = {0};
    for (uint64_t i = 0; i < 81; i++) {
        uint64_t d = (uint64_t)(full[i] - 1u);
        uint64_t slot = (uint64_t)t->jcz_cell_band[i] * 9u + d;
        full_poss[slot] |= t->jcz_cell_pos[i];
    }

    uint64_t lo = 0, hi = init_hi;
    if (hi > 34u) {
        JczState st0 = jcz_init_subset(t, full, pos, 34u, 81u);
        if (jcz_full_update(t, &st0) && !jcz_has_alt_fast(t, &st0, full)) {
            lo = 34u;
        } else {
            uint64_t mr = jcz_harvest_witness(&st0, full_poss, rank, &ua);
            hi = (mr < 34u) ? mr : 33u;
        }
    }
    while (lo < hi) {
        uint64_t mid = (lo + hi + 1u) / 2u;
        JczState st = jcz_init_subset(t, full, pos, mid, 81u);
        if (jcz_full_update(t, &st) && !jcz_has_alt_fast(t, &st, full)) {
            lo = mid;
        } else {
            uint64_t mr = jcz_harvest_witness(&st, full_poss, rank, &ua);
            hi = (mr < mid) ? mr : (mid - 1u);
        }
    }

    uint64_t alive_lo = 0xffffffffffffffffULL;
    uint64_t alive_hi = 0x1ffffULL;
    uint64_t clues = 81u - lo;
    for (uint64_t i = 0; i < lo; i++) {
        uint64_t c = pos[i];
        puzzle[c] = 0u;
        if (c < 64u) alive_lo &= ~(1ULL << c); else alive_hi &= ~(1ULL << (c - 64u));
    }

    JczState base = jcz_blank();
    uint8_t active[128] = {0};
    uint64_t n_active = 0;

    uint64_t klo = 0, khi = 0;
    uint64_t lo_cell = pos[lo];
    if (lo_cell < 64u) klo = 1ULL << lo_cell; else khi = 1ULL << (lo_cell - 64u);
    ua_finalize(&ua, alive_lo, alive_hi, &klo, &khi);

    uint64_t ml = klo;
    while (ml) {
        uint64_t cell = (uint64_t)__builtin_ctzll(ml);
        ml &= ml - 1ULL;
        uint64_t d = (uint64_t)(full[cell] - 1u);
        uint64_t sb = (uint64_t)t->jcz_cell_band[cell] * 9u + d;
        base.poss[sb] &= t->jcz_same_band_ok[t->jcz_cell_bpos[cell]];
        base.dirty |= (1u << sb);
    }
    uint64_t mh = khi;
    while (mh) {
        uint64_t cell = 64u + (uint64_t)__builtin_ctzll(mh);
        mh &= mh - 1ULL;
        uint64_t d = (uint64_t)(full[cell] - 1u);
        uint64_t sb = (uint64_t)t->jcz_cell_band[cell] * 9u + d;
        base.poss[sb] &= t->jcz_same_band_ok[t->jcz_cell_bpos[cell]];
        base.dirty |= (1u << sb);
    }

    for (uint64_t idx = lo + 1u; idx < 81u; idx++) {
        uint64_t cell = pos[idx];
        bool is_kept = (cell < 64u) ? ((klo & (1ULL << cell)) != 0ULL) : ((khi & (1ULL << (cell - 64u))) != 0ULL);
        if (!is_kept) active[n_active++] = (uint8_t)cell;
    }
    jcz_full_update(t, &base);

    if (n_active > 0u) {
        minimize_range(t, &base, puzzle, &alive_lo, &alive_hi, active, full, &ua, 0u, n_active, &clues);
    }
    return clues;
}

uint32_t count_solutions(const Tables *t, const uint8_t puzzle[81], uint32_t limit) {
    if (limit == 0u) return 0u;
    JczState st;
    if (!jcz_init_from_grid(t, puzzle, &st)) return 0u;
    if (!jcz_full_update(t, &st)) return 0u;
    return jcz_count_rec(t, &st, limit);
}

bool is_unique(const Tables *t, const uint8_t puzzle[81]) {
    return count_solutions(t, puzzle, 2u) == 1u;
}

bool solve_grid(const Tables *t, const uint8_t puzzle[81], uint8_t out_sol[81]) {
    JczState st;
    if (!jcz_init_from_grid(t, puzzle, &st)) return false;
    if (!jcz_full_update(t, &st)) return false;
    if (!jcz_solve_one(t, &st)) return false;
    jcz_extract(&st, out_sol);
    return true;
}

bool is_valid_solution(const uint8_t grid[81]) {
    uint16_t rows[9] = {0}, cols[9] = {0}, boxes[9] = {0};
    for (int i = 0; i < 81; i++) {
        uint8_t v = grid[i];
        if (v < 1u || v > 9u) return false;
        uint16_t bit = (uint16_t)(1u << (v - 1u));
        int r = i / 9, c = i % 9, bx = (r / 3) * 3 + (c / 3);
        if ((rows[r] | cols[c] | boxes[bx]) & bit) return false;
        rows[r] |= bit; cols[c] |= bit; boxes[bx] |= bit;
    }
    return true;
}
