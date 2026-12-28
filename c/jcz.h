#ifndef JCZ_H
#define JCZ_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdalign.h>
#include <immintrin.h>

typedef struct {
    uint64_t s0, s1, s2, s3;
} Rng;

static inline uint64_t splitmix64(uint64_t *x) {
    *x += 0x9e3779b97f4a7c15ULL;
    uint64_t z = (*x ^ (*x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

static inline Rng rng_from_seed(uint64_t seed) {
    uint64_t x = seed;
    Rng r;
    r.s0 = splitmix64(&x);
    r.s1 = splitmix64(&x);
    r.s2 = splitmix64(&x);
    r.s3 = splitmix64(&x);
    return r;
}

static inline uint64_t rotl64(uint64_t x, int k) {
    return (x << k) | (x >> (64 - k));
}

static inline uint64_t rng_next_u64(Rng *r) {
    uint64_t res = rotl64(r->s1 * 5ULL, 7) * 9ULL;
    uint64_t t = r->s1 << 17;
    r->s2 ^= r->s0;
    r->s3 ^= r->s1;
    r->s1 ^= r->s2;
    r->s0 ^= r->s3;
    r->s2 ^= t;
    r->s3 = rotl64(r->s3, 45);
    return res;
}

static inline uint64_t rng_next_bound(Rng *r, uint64_t n) {
    uint64_t v = rng_next_u64(r) & 0xffffffffULL;
    return (v * n) >> 32;
}

// Hot-first JCZ lookup tables (identical layout to Blood generator.blood)
typedef struct {
    alignas(64) uint8_t  jcz_minirow_occ[512];
    alignas(64) uint64_t jcz_closed_forced[512];
    alignas(64) uint64_t jcz_neigh_col[512];
    alignas(64) uint32_t jcz_expand[512];
    alignas(64) uint32_t jcz_same_band_ok[32];
    alignas(64) uint16_t jcz_neigh_pair[32];
    alignas(64) uint32_t jcz_rowbox[64];
    alignas(64) uint32_t jcz_cell_units[128];
    alignas(64) uint32_t jcz_cell_pos[128];
    alignas(64) uint8_t  jcz_cell_band[128];
    alignas(64) uint8_t  jcz_cell_bpos[128];
} Tables;

typedef struct {
    alignas(32) uint32_t poss[32];
    uint32_t dirty;
    uint32_t unsolved[4];
    uint32_t pairs[4];
} JczState;

static inline bool jcz_is_solved(const JczState *st) {
    return (st->unsolved[0] | st->unsolved[1] | st->unsolved[2]) == 0u;
}

static inline uint32_t jcz_cell_cands(const JczState *st, uint64_t band, uint32_t bit) {
    uint64_t base = band * 9u;
    __m256i v = _mm256_loadu_si256((const __m256i *)(st->poss + base));
    __m256i bvec = _mm256_set1_epi32((int)bit);
    __m256i zero = _mm256_setzero_si256();
    __m256i eq = _mm256_cmpeq_epi32(_mm256_and_si256(v, bvec), zero);
    uint32_t m8 = (uint32_t)(~_mm256_movemask_ps(_mm256_castsi256_ps(eq))) & 0xffu;
    uint32_t m9 = (st->poss[base + 8u] & bit) ? 256u : 0u;
    return m8 | m9;
}

// Hot kernel (implemented in jcz_kernel.c; later swappable with jcz_kernel.S)
bool jcz_full_update(const Tables *restrict t, JczState *restrict st);

// Generator & solver API (implemented in generator.c)
void tables_build(Tables *t);
void generate_full(const Tables *t, Rng *rng, uint8_t out_full[81]);
uint64_t create_minimal_puzzle(const Tables *t, const uint8_t full[81], Rng *rng, uint8_t out_puzzle[81]);
uint32_t count_solutions(const Tables *t, const uint8_t puzzle[81], uint32_t limit);
bool is_unique(const Tables *t, const uint8_t puzzle[81]);
bool solve_grid(const Tables *t, const uint8_t puzzle[81], uint8_t out_sol[81]);
bool is_valid_solution(const uint8_t grid[81]);

#endif
