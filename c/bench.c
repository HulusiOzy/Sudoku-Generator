#define _POSIX_C_SOURCE 200809L
#include "jcz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static void fmt_grid(const uint8_t g[81], char out[82]) {
    for (int i = 0; i < 81; i++) out[i] = g[i] ? (char)('0' + g[i]) : '.';
    out[81] = '\0';
}

typedef struct {
    const Tables *t;
    uint64_t seed;
    uint64_t count;
    uint64_t clue_sum;
} WorkerArg;

static void *mt_worker(void *arg) {
    WorkerArg *w = (WorkerArg *)arg;
    Rng rng = rng_from_seed(w->seed);
    uint64_t sum = 0;
    uint8_t full[81], puz[81];
    for (uint64_t i = 0; i < w->count; i++) {
        generate_full(w->t, &rng, full);
        sum += create_minimal_puzzle(w->t, full, &rng, puz);
    }
    w->clue_sum = sum;
    return NULL;
}

int main(int argc, char **argv) {
    Tables t;
    tables_build(&t);

    // 1. Correctness & strict minimality check
    Rng crng = rng_from_seed(42ULL);
    uint8_t full[81], puz[81], sol[81];
    char s_puz[82], s_sol[82];
    for (int i = 0; i < 100; i++) {
        generate_full(&t, &crng, full);
        if (!is_valid_solution(full)) { fprintf(stderr, "FAIL: invalid full grid\n"); return 1; }
        uint64_t clues = create_minimal_puzzle(&t, full, &crng, puz);
        if (i == 0) {
            fmt_grid(puz, s_puz);
            fmt_grid(full, s_sol);
            printf("Seed=42 #0: clues=%llu\n  puz: %s\n  sol: %s\n", (unsigned long long)clues, s_puz, s_sol);
        }
        if (!is_unique(&t, puz)) { fprintf(stderr, "FAIL: non-unique puzzle %d\n", i); return 1; }
        if (!solve_grid(&t, puz, sol) || memcmp(sol, full, 81) != 0) {
            fprintf(stderr, "FAIL: solve mismatch %d\n", i); return 1;
        }
        uint64_t counted = 0;
        for (int c = 0; c < 81; c++) {
            if (puz[c]) {
                counted++;
                uint8_t rem[81];
                memcpy(rem, puz, 81);
                rem[c] = 0;
                if (count_solutions(&t, rem, 2u) != 2u) {
                    fprintf(stderr, "FAIL: non-minimal puzzle %d cell %d\n", i, c); return 1;
                }
            }
        }
        if (counted != clues) { fprintf(stderr, "FAIL: clue count mismatch\n"); return 1; }
    }
    printf("Verify: 100/100 strictly unique & strictly minimal OK\n");

    if (argc > 1 && strcmp(argv[1], "--verify-only") == 0) return 0;

    // 2. [1T] generate_full (20,000)
    Rng rng = rng_from_seed(42ULL);
    const uint64_t n_full = 20000;
    uint64_t sink = 0;
    uint64_t t0 = now_ns();
    for (uint64_t i = 0; i < n_full; i++) {
        generate_full(&t, &rng, full);
        sink += full[0];
    }
    uint64_t t1 = now_ns();
    double dt_full = (double)(t1 - t0) / 1e6;
    printf("[1T] generate_full:    %llu in %.1f ms -> %.0f/sec (%.2f us/grid)\n",
           (unsigned long long)n_full, dt_full, (double)n_full * 1e9 / (double)(t1 - t0),
           (double)(t1 - t0) / (double)n_full / 1000.0);

    // 3. [1T] full + minimal (10,000, exact same seed=42 as Blood --bench)
    rng = rng_from_seed(42ULL);
    const uint64_t n_min = 10000;
    uint8_t (*saved)[81] = malloc(n_min * 81);
    uint64_t clue_sum = 0;
    uint64_t t2 = now_ns();
    for (uint64_t i = 0; i < n_min; i++) {
        generate_full(&t, &rng, full);
        clue_sum += create_minimal_puzzle(&t, full, &rng, saved[i]);
    }
    uint64_t t3 = now_ns();
    double dt_min = (double)(t3 - t2) / 1e6;
    printf("[1T] full + minimal:   %llu in %.1f ms -> %.0f/sec (%.2f us/puz, avg=%.2f clues)\n",
           (unsigned long long)n_min, dt_min, (double)n_min * 1e9 / (double)(t3 - t2),
           (double)(t3 - t2) / (double)n_min / 1000.0, (double)clue_sum / (double)n_min);

    // 4. [1T] is_unique on those 10,000 minimal puzzles
    uint64_t u_ok = 0;
    uint64_t t4 = now_ns();
    for (uint64_t i = 0; i < n_min; i++) {
        u_ok += is_unique(&t, saved[i]) ? 1ULL : 0ULL;
    }
    uint64_t t5 = now_ns();
    double dt_uniq = (double)(t5 - t4) / 1e6;
    printf("[1T] is_unique:        %llu in %.1f ms -> %.0f/sec (%.2f us/puz, ok=%llu)\n",
           (unsigned long long)n_min, dt_uniq, (double)n_min * 1e9 / (double)(t5 - t4),
           (double)(t5 - t4) / (double)n_min / 1000.0, (unsigned long long)u_ok);
    free(saved);

    // 5. [12T] full + minimal (24,000)
    const int n_threads = 12;
    const uint64_t per_t = 2000;
    pthread_t th[12];
    WorkerArg wa[12];
    uint64_t t6 = now_ns();
    for (int i = 0; i < n_threads; i++) {
        wa[i].t = &t;
        wa[i].seed = 1000ULL + (uint64_t)i * 7919ULL;
        wa[i].count = per_t;
        wa[i].clue_sum = 0;
        pthread_create(&th[i], NULL, mt_worker, &wa[i]);
    }
    uint64_t mt_clues = 0;
    for (int i = 0; i < n_threads; i++) {
        pthread_join(th[i], NULL);
        mt_clues += wa[i].clue_sum;
    }
    uint64_t t7 = now_ns();
    uint64_t mt_tot = (uint64_t)n_threads * per_t;
    double dt_mt = (double)(t7 - t6) / 1e6;
    printf("[12T] full + minimal:  %llu in %.1f ms -> %.0f/sec (sink=%llu)\n",
           (unsigned long long)mt_tot, dt_mt, (double)mt_tot * 1e9 / (double)(t7 - t6),
           (unsigned long long)(sink + mt_clues));

    return 0;
}
