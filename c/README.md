# C11 & x86-64 AVX2/BMI2 Port (`c-asm` branch)

Bit-for-bit identical port of the Blood Sudoku generator (`lib.blood`) into modular C11 + a swappable hand-written x86-64 AVX2/BMI2 propagation kernel (`jcz_kernel.S`).

## Build & Run

Requires `clang` (recommended) or `gcc` on an x86-64 CPU with AVX2 + BMI1/BMI2:

```bash
make test    # verify 100/100 strictly unique & strictly minimal puzzles (C + ASM)
make bench   # run 1T & 12T benchmarks for both C and x86-64 ASM kernels
```

## Layout

- `jcz.h` — `Rng`, `Tables`, 32-byte aligned `JczState`, and public API
- `jcz_kernel.c` — C11 hot propagation kernel (BMI2 `pext` zero-load minirow shrink + AVX2 band sweep + Wallace-tree CSA)
- `jcz_kernel.S` — Hand-written x86-64 GAS (`.intel_syntax noprefix`) drop-in replacement for `jcz_full_update`
- `generator.c` — 3-diagonal-box `generate_full`, 18-pair UA4/6/8 pool, binary-search witness harvesting, known-solution exclusion, $O(k \log k)$ divide-and-conquer `minimize_range`
- `bench.c` — Correctness verifier + 1T/12T benchmark harness

## Benchmarks (Intel i7-9750H, 6C/12T, Clang 23.1 `-O3 -march=native -flto`)

| Variant | `[1T]` `generate_full` | `[1T]` `full + minimal` | `[1T]` `is_unique` | `[12T]` `full + minimal` |
|---|---:|---:|---:|---:|
| C11 + BMI2 `pext` (`jcz_kernel.c`) | ~463k–476k/s (`2.1 µs`) | ~25k–27.3k/s (`36.7 µs`) | ~495k–543k/s (`1.8 µs`) | ~165k–177k/s |
| x86-64 ASM (`jcz_kernel.S`) | ~446k–461k/s (`2.2 µs`) | ~25.6k–27.0k/s (`37.0 µs`) | ~483k–530k/s (`1.9 µs`) | ~165k–181k/s |
