# SNA-CSP: SN-list based Algorithm for Closed Sequential Pattern Mining

An algorithm for mining **closed sequential patterns** using **SN-lists** (Sequence Node lists). This work adapts the NAFCP approach (Le & Vo, Expert Systems with Applications, 2015) — originally designed for closed frequent itemset mining with N-lists — to the domain of sequential pattern mining using the SN-list data structure from [SNA-SPM](https://github.com/makhloufledmi/SNA-SPM).

## Overview

Sequential pattern mining produces an exponential number of patterns, especially at low support thresholds or with long sequences. Mining only **closed** sequential patterns provides a compact, lossless representation: the full set of frequent sequential patterns (with their supports) can be derived from the closed set.

**SNA-CSP** combines:
1. **SN-list** representation (4-tuple: `<foreIndex, backIndex, event, count>`) built on a PPC-tree with event information, enabling efficient support counting for both item-extensions and sequence-extensions.
2. **Closure detection** adapted from NAFCP:
   - **Backward Extension Check**: If any single-item extension of a pattern P has the same support as P, then P is not closed.
   - **Subsumption Check**: A hash table keyed by support ensures a pattern is not output if it is a sub-sequence of an already-discovered closed pattern with the same support.

## Algorithm

```
Input:  Sequence database D, minimum support threshold minsup
Output: Set of all closed sequential patterns

1. Scan D, compute item supports, filter infrequent items
2. Build PPC-tree with event labels from the filtered database
3. Assign pre-order and post-order ranks to PPC-tree nodes
4. Generate SN-lists for all frequent 1-items
5. Depth-first traversal of the search space:
   a. For each node, generate children via item-extension and sequence-extension
      using SN-list intersection
   b. Backward Extension Check: if any child has support == parent support,
      mark parent as NOT closed
   c. Subsumption Check: if pattern is a sub-sequence of a stored closed pattern
      with the same support, skip it
   d. If both checks pass, output the pattern as closed
   e. Recurse into children
```

## Compilation

```bash
g++ -std=c++17 -O2 -o sna_csp main.cpp
```

## Usage

```bash
./sna_csp <DATAFILE> <MINSUP> <OUTPUT> <PRUNING>
```

| Parameter | Description |
|-----------|-------------|
| `DATAFILE` | Path to a sequence database in SPMF format |
| `MINSUP` | Minimum support: fraction (e.g., `0.5`) or absolute count (e.g., `2`) |
| `OUTPUT` | `1` = write closed patterns to `csp_output.txt`; `0` = count only |
| `PRUNING` | `1` = enable SN-list forward pruning; `0` = disable |

### Example

```bash
./sna_csp sdb.txt 0.5 1 1
```

Output:
```
Database: 4 sequences, 6 frequent items, MinSup=2
Nb.Nodes:53, Nb.ClosedPatterns:29, Nb.AllFreqPatterns:53, Nb.Nodes.Pruned:116, Avg.NLLen:2.81
Time: 0.000 seconds
```

## Input Format (SPMF)

Each line represents one sequence. Items are space-separated integers:
- `-1` separates itemsets within a sequence
- `-2` marks end of sequence

Example (`sdb.txt`):
```
1 -1 1 2 3 -1 1 3 -1 4 -1 3 6 -1 -2
1 4 -1 3 -1 2 3 -1 1 7 -1 -2
7 6 -1 1 2 -1 4 6 -1 3 -1 2 -1 -2
7 -1 5 -1 1 6 -1 3 -1 2 -1 3 -1 -2
```

## Output Format

Each line in `csp_output.txt` is a closed sequential pattern:
- Items within the same itemset are space-separated
- Itemsets are separated by commas
- Support is shown in parentheses

Example:
```
1, 3, 3 (3)
1, 2 3, 1 (2)
```

Meaning: `<{1}, {3}, {3}>` with support 3, and `<{1}, {2,3}, {1}>` with support 2.

## Datasets

Compatible with any SPMF-format sequence database. Example datasets from SNA-SPM:
- `sdb.txt` — small toy example
- `SIGN.txt`, `BIBLE.txt`, `MSNBC.txt`, `BMS.txt`, `FIFA.txt`, etc.

## References

- T. Le, B. Vo, "An N-list-based algorithm for mining frequent closed patterns," *Expert Systems with Applications*, vol. 42, no. 19, pp. 6648–6657, 2015. [DOI:10.1016/j.eswa.2015.04.048](https://doi.org/10.1016/j.eswa.2015.04.048)
- SNA-SPM: [https://github.com/makhloufledmi/SNA-SPM](https://github.com/makhloufledmi/SNA-SPM)

## License

MIT
