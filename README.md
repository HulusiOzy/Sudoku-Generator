# Sudoku Generator

9x9 minimal Sudoku generator and 49-strategy human solver in [Blood](https://blood-lang.org/).

```bash
blood test
blood build --opt 3 --lto thin -o sudoku
./sudoku                 # generate 1 minimal puzzle
./sudoku --solve <grid>  # solve an 81-char grid with human strategies
./sudoku --find <id>     # find a puzzle requiring technique <id>
./sudoku --list          # list all 49 technique IDs
./sudoku --bench         # run generator + solver benchmark
```

# Credit

All strategies and ideas taken from [Sudoku Wiki](https://www.sudokuwiki.org/).

# License

Copyright (C) 2026 Hulusi Erin Ozyahyalar

Licensed under the GNU Affero General Public License, version 3. See [LICENSE](LICENSE).
