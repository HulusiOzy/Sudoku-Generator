CC      ?= clang
CFLAGS  ?= -O3 -march=native -flto -Wall -Wextra -pthread

.PHONY: all c asm test bench clean

all: bench_c bench_asm

bench_c: jcz.h jcz_kernel.c generator.c bench.c
	$(CC) $(CFLAGS) jcz_kernel.c generator.c bench.c -o $@

bench_asm: jcz.h jcz_kernel.S generator.c bench.c
	$(CC) $(CFLAGS) jcz_kernel.S generator.c bench.c -o $@

c: bench_c
asm: bench_asm

test: bench_c bench_asm
	./bench_c --verify-only
	./bench_asm --verify-only

bench: bench_c bench_asm
	@echo "=== C (BMI2 pext + AVX2) ==="
	./bench_c
	@echo "=== x86-64 ASM (jcz_kernel.S) ==="
	./bench_asm

clean:
	rm -f bench_c bench_asm *.o
