#include "jcz.h"

static inline uint64_t jcz_shrink_band(const Tables *restrict t, uint32_t m) {
#if defined(__BMI2__) && !defined(__znver1__) && !defined(__znver2__)
    // Hardware 3-cycle pext on Intel Haswell+ and AMD Zen 3+
    (void)t;
    uint32_t occ = m | (m >> 1) | (m >> 2);
    return (uint64_t)_pext_u32(occ, 0x01249249u);
#else
    // Avoid microcoded ~18-cycle pext on AMD Zen 1/2 (e.g. EPYC Rome) and non-BMI2 CPUs
    uint64_t r0 = t->jcz_minirow_occ[m & 511u];
    uint64_t r1 = t->jcz_minirow_occ[(m >> 9) & 511u];
    uint64_t r2 = t->jcz_minirow_occ[(m >> 18) & 511u];
    return (r0 | (r1 << 3) | (r2 << 6)) & 511u;
#endif
}

static inline bool jcz_update_subband(const Tables *restrict t, JczState *restrict st, uint64_t sb, uint32_t *restrict out_dirty) {
    uint32_t m0 = st->poss[sb];
    uint64_t s = jcz_shrink_band(t, m0);
    uint64_t cf = t->jcz_closed_forced[s];
    uint32_t allowed = (uint32_t)cf;
    if (__builtin_expect(allowed == 0u, 0)) {
        return false;
    }
    uint32_t m = m0 & allowed;

    uint64_t cols = (m | (m >> 9) | (m >> 18)) & 0x1ffu;
    uint64_t nc = t->jcz_neigh_col[cols];
    uint32_t ok = (uint32_t)nc;
    uint32_t np = t->jcz_neigh_pair[sb];
    uint64_t n1 = np & 31u;
    uint64_t n2 = (np >> 8) & 31u;
    uint32_t o1 = st->poss[n1];
    uint32_t o2 = st->poss[n2];
    uint32_t w1 = o1 & ok;
    uint32_t w2 = o2 & ok;
    st->poss[n1] = w1;
    st->poss[n2] = w2;
    uint32_t dirty = (w1 != o1 ? (1u << n1) : 0u) | (w2 != o2 ? (1u << n2) : 0u);

    uint64_t solved_mr = ((cf & nc) >> 32) & 511u;
    if (solved_mr == 0u) {
        st->poss[sb] = m;
        *out_dirty = dirty;
        return true;
    }

    uint32_t solved = t->jcz_expand[solved_mr] & m;
    uint32_t keep = ~solved;
    uint64_t band = (sb < 9u) ? 0u : ((sb < 18u) ? 1u : 2u);
    uint64_t base = band * 9u;
    st->unsolved[band] &= keep;

    __m256i v = _mm256_loadu_si256((const __m256i *)(st->poss + base));
    __m256i nv = _mm256_and_si256(v, _mm256_set1_epi32((int)keep));
    _mm256_storeu_si256((__m256i *)(st->poss + base), nv);
    __m256i eq = _mm256_cmpeq_epi32(nv, v);
    uint32_t m8 = (uint32_t)(~_mm256_movemask_ps(_mm256_castsi256_ps(eq))) & 0xffu;

    uint32_t v8 = st->poss[base + 8u];
    uint32_t nv8 = v8 & keep;
    st->poss[base + 8u] = nv8;
    uint32_t sw = m8 | (nv8 != v8 ? 256u : 0u);

    st->poss[sb] = m;
    *out_dirty = dirty | ((sw << base) & ~(1u << sb));
    return true;
}

static inline bool jcz_update_all(const Tables *restrict t, JczState *restrict st, uint32_t pending) {
    for (;;) {
        uint32_t batch = pending;
        if (batch == 0u) return true;
        pending = 0u;
        while (batch != 0u) {
            uint64_t sb = (uint64_t)__builtin_ctz(batch);
            batch &= batch - 1u;
            pending &= ~(1u << sb);
            uint32_t d = 0u;
            if (!jcz_update_subband(t, st, sb, &d)) return false;
            pending |= d;
        }
    }
}

static inline bool jcz_naked_singles(const Tables *restrict t, JczState *restrict st, uint32_t *restrict out_dirty) {
    const uint32_t all27 = 0x07ffffffu;
    uint32_t new_dirty = 0u;
    __m256i zero = _mm256_setzero_si256();

    for (uint64_t band = 0u; band < 3u; band++) {
        uint32_t un = st->unsolved[band];
        if (un == 0u) {
            st->pairs[band] = 0u;
            continue;
        }
        uint64_t base = band * 9u;
        // 1964 Wallace-tree Carry-Save Adder (CSA) vertical popcount across 9 digit masks
        uint32_t a0 = st->poss[base + 0u];
        uint32_t b0 = st->poss[base + 1u];
        uint32_t x0 = a0 ^ b0;
        uint32_t c0 = st->poss[base + 2u];
        uint32_t s0 = x0 ^ c0;
        uint32_t k0 = (a0 & b0) | (c0 & x0);

        uint32_t a1 = st->poss[base + 3u];
        uint32_t b1 = st->poss[base + 4u];
        uint32_t x1 = a1 ^ b1;
        uint32_t c1 = st->poss[base + 5u];
        uint32_t s1 = x1 ^ c1;
        uint32_t k1 = (a1 & b1) | (c1 & x1);

        uint32_t a2 = st->poss[base + 6u];
        uint32_t b2 = st->poss[base + 7u];
        uint32_t x2 = a2 ^ b2;
        uint32_t c2 = st->poss[base + 8u];
        uint32_t s2 = x2 ^ c2;
        uint32_t k2 = (a2 & b2) | (c2 & x2);

        uint32_t xs = s0 ^ s1;
        uint32_t sum_lo = xs ^ s2;
        uint32_t c_lo = (s0 & s1) | (s2 & xs);

        uint32_t k01 = k0 | k1;
        uint32_t k23 = k2 | c_lo;
        uint32_t ge2 = k01 | k23;
        if ((sum_lo | ge2) != all27) {
            return false;
        }
        uint32_t ge4 = (k0 & k1) | (k2 & c_lo) | (k01 & k23);
        st->pairs[band] = (~sum_lo) & (ge2 ^ ge4);
        uint32_t singles = (~ge2) & un;
        if (singles == 0u) continue;

        __m256i v = _mm256_loadu_si256((const __m256i *)(st->poss + base));
        while (singles != 0u) {
            uint64_t pos = (uint64_t)__builtin_ctz(singles);
            uint32_t bit = 1u << pos;
            singles &= singles - 1u;
            __m256i eq = _mm256_cmpeq_epi32(_mm256_and_si256(v, _mm256_set1_epi32((int)bit)), zero);
            uint32_t m8 = (uint32_t)(~_mm256_movemask_ps(_mm256_castsi256_ps(eq))) & 0xffu;
            uint64_t d = (uint64_t)__builtin_ctz(m8 | 256u);
            uint64_t sb = base + d;
            uint32_t cur = st->poss[sb];
            if ((cur & bit) == 0u) return false;
            st->poss[sb] = cur & t->jcz_same_band_ok[pos];
            new_dirty |= (1u << sb);
        }
    }
    *out_dirty = new_dirty;
    return true;
}

bool jcz_full_update(const Tables *restrict t, JczState *restrict st) {
    uint32_t pending = st->dirty;
    st->dirty = 0u;
    for (;;) {
        if (!jcz_update_all(t, st, pending)) return false;
        if (jcz_is_solved(st)) return true;
        uint32_t nd = 0u;
        if (!jcz_naked_singles(t, st, &nd)) return false;
        if (nd == 0u) return true;
        pending = nd;
    }
}
