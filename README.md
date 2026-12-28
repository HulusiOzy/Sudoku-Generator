# sudoku

Fast, 100% safe, zero-capability (`caps: []`) 9x9 minimal Sudoku generator and solver in [Blood](https://blood-lang.org/).

- **Zero `unsafe`, zero FFI, zero host capabilities (`caps: []`)**
- **100% loop-proved bounds safety** (`blood profile --prove`)
- **~24,000–26,000 strictly minimal puzzles/sec** on 1 thread (~400,000 full grids/sec) on a mobile i7-9750H (`--opt 3 --lto full`)
- Built on a `27×u32` JCZSolve band-digit bitboard core with safe AVX2 `std.simd`, Wallace-tree CSA popcount, packed `u64` permutation-closure LUTs, 18-pair unavoidable-set (UA4/6/8) pool, witness UA harvesting, known-solution exclusion, and $O(k \log k)$ divide-and-conquer minimization.

## Install

```bash
blood pkg add github:HulusiOzy/sudoku@v0.1.0
```

## Quickstart

```blood
namespace app

pub fn main() needs { std.sys.Stdio } fails { std.sys.IoError, std.Malformed } {
    let t = sudoku.Tables.build()
    let rng = sudoku.Rng.from_seed(42u64)

    // Generate a strictly minimal, uniquely solvable puzzle + its solution
    let (puzzle, solution, clues) = sudoku.generate_minimal(t, mut rng)
    let p_str = sudoku.format_grid(puzzle)?
    let s_str = sudoku.format_grid(solution)?
    std.sys.Stdio.write_out("clues=$clues\npuzzle:   $p_str\nsolution: $s_str\n")?

    // Solve or verify any 81-char grid
    match sudoku.solve(t, puzzle) {
        .Some(sol) => {
            assert sudoku.is_valid_solution(sol)
        }
        .None => {}
    }
}
```

## API

| Symbol | Description |
|---|---|
| `Tables.build() -> Tables` | Precomputes the compact JCZ lookup tables (build once, reuse everywhere). |
| `Rng.from_seed(seed: u64) -> Rng` | Deterministic xoshiro256** PRNG seeded via SplitMix64. |
| `generate_full(t, mut rng) -> [u8; 81]` | Generates a random valid solved 9x9 grid. |
| `create_minimal_puzzle(t, full, mut rng) -> ([u8; 81], u64)` | Carves a strictly minimal, uniquely solvable puzzle from `full`, returning `(puzzle, clue_count)`. |
| `generate_minimal(t, mut rng) -> ([u8; 81], [u8; 81], u64)` | Convenience wrapper returning `(puzzle, solution, clue_count)`. |
| `solve(t, puzzle) -> Option<[u8; 81]>` | Fast JCZ solver returning a solution if solvable. |
| `is_unique(t, puzzle) -> bool` | Returns `true` iff `puzzle` has exactly one solution. |
| `count_solutions(t, puzzle, limit: u32) -> u32` | Counts solutions up to `limit`. |
| `is_valid_solution(grid: [u8; 81]) -> bool` | Verifies all 81 cells are `1..9` with valid rows, columns, and boxes. |
| `parse_grid(s: str) -> Option<[u8; 81]>` | Parses an 81-char string (`1..9`, `.` or `0` for empty). |
| `format_grid(grid: [u8; 81]) -> str fails { std.Malformed }` | Formats a grid as an 81-char string (`.` for empty). |

## License

MIT — see [LICENSE](LICENSE).
