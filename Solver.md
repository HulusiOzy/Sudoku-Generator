# Solver.c Reference

## Types

| Type | Alias for | Purpose |
|------|-----------|---------|
| `u16` | `uint16_t` | 16-bit bitmasks for candidates and position masks |
| `u8` | `uint8_t` | Cell indices and small lookup values |
| `technique_fn` | `int (*)(void)` | Function pointer type for solving techniques |

## Global Lookup Tables (constant after `init_tables`)

| Variable | Type | Purpose |
|----------|------|---------|
| `cell_row[81]` | `u8` | Row index (0-8) for each cell |
| `cell_col[81]` | `u8` | Column index (0-8) for each cell |
| `cell_box[81]` | `u8` | Box index (0-8) for each cell |
| `cell_boxpos[81]` | `u8` | Position within its box (0-8) for each cell |
| `peers[81][20]` | `u8` | The 20 peer cells (same row, col, or box) for each cell |
| `box_cell[9][9]` | `u8` | Maps (box, box-position) to the flat cell index (0-80) |

## Puzzle State (mutable, reset per puzzle)

| Variable | Type | Purpose |
|----------|------|---------|
| `grid[81]` | `u8` | Placed digit per cell (1-9), 0 if unsolved |
| `cands[81]` | `u16` | Bitmask of remaining candidate digits per cell (bits 0-8 = digits 1-9) |
| `row_mask[9][9]` | `u16` | `row_mask[d][r]` = bitmask of columns in row `r` where digit `d` is still a candidate |
| `col_mask[9][9]` | `u16` | `col_mask[d][c]` = bitmask of rows in column `c` where digit `d` is still a candidate |
| `box_mask[9][9]` | `u16` | `box_mask[d][b]` = bitmask of box-positions in box `b` where digit `d` is still a candidate |
| `unsolved` | `int` | Count of unsolved cells remaining; set to -1 on contradiction |

## Functions

### `init_tables`
Populates all constant lookup tables (`cell_row`, `cell_col`, `cell_box`, `cell_boxpos`, `peers`, `box_cell`). Called once at startup.

### `eliminate(i, d)` -> `int`
Removes digit `d` as a candidate from cell `i`. Updates `cands`, `row_mask`, `col_mask`, and `box_mask`. Returns:
- `-1` if digit was already absent (no-op)
- `-2` if the cell now has zero candidates (contradiction)
- `i` if the cell became a naked single (one candidate left)

### `place(i, d)`
Places digit `d` (0-indexed) into cell `i`. Clears the cell from all digit masks, zeroes out the placed digit's row/col/box masks, sets `grid[i]`, and decrements `unsolved`. Does not touch peer candidates — that's `update_candidates`' job.

### `update_candidates`
Constraint propagation loop. Scans all solved cells and eliminates their digits from peers via `eliminate`. Then scans for naked singles (cells with exactly one candidate left) and places them. Repeats until no new placements are made or a contradiction is hit.

### `init_puzzle(s)`
Resets all puzzle state to a blank grid (all candidates alive), places each given clue from the 81-character string `s`, then calls `update_candidates` to fully propagate.

### `hidden_singles` -> `int`
Scans `row_mask`, `col_mask`, and `box_mask` for any digit that has exactly one remaining position in a unit. Places it and returns 1 if found, 0 otherwise.

### `pointing` -> `int`
Pointing pairs/triples: if a digit in a box is confined to a single row or column, eliminates that digit from the rest of that row/column outside the box. Returns 1 if any elimination was made.

### `box_line` -> `int`
Box-line reduction (dual of pointing): if a digit in a row or column is confined to a single box, eliminates that digit from the rest of that box. Returns 1 if any elimination was made.

### `naked_pairs_in_unit(cells)` -> `int`
Checks a single 9-cell unit for two cells sharing the same 2-candidate set. If found, eliminates those two digits from all other cells in the unit. Returns 1 if any elimination was made.

### `naked_pairs` -> `int`
Runs `naked_pairs_in_unit` across all 27 units (9 rows, 9 columns, 9 boxes).

### `hidden_pairs_in_masks(masks, unit_cells_from_bit)` -> `int`
Checks a single unit's digit-position masks for two digits that only appear in the same two cells. If found, strips all other candidates from those cells. Returns 1 if any elimination was made.

### `hidden_pairs` -> `int`
Runs `hidden_pairs_in_masks` across all 27 units.

### `naked_triples_in_unit(cells)` -> `int`
Checks a single 9-cell unit for three cells whose combined candidates form exactly 3 digits. Eliminates those digits from all other cells in the unit. Returns 1 if any elimination was made.

### `naked_triples` -> `int`
Runs `naked_triples_in_unit` across all 27 units.

### `hidden_triples_in_masks(masks, unit_cells_from_bit)` -> `int`
Checks a single unit's digit-position masks for three digits confined to the same three cells. Strips all other candidates from those cells. Returns 1 if any elimination was made.

### `hidden_triples` -> `int`
Runs `hidden_triples_in_masks` across all 27 units.

### `solve`
Main solve loop. Repeatedly tries each technique in order (simplest first). When a technique makes progress, calls `update_candidates` to propagate, then restarts from the simplest. Stops when the puzzle is solved or no technique makes progress.

### `main`
Initializes lookup tables, reads 81-character puzzle strings from stdin (one per line), solves each, and prints the solution (or `.` for unsolved cells).

## Technique Priority (applied in this order)

1. Hidden singles
2. Pointing pairs/triples
3. Box-line reduction
4. Naked pairs
5. Hidden pairs
6. Naked triples
7. Hidden triples
