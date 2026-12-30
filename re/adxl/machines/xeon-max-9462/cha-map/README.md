# CHA map: which CHA serves an address, and where it is on the chip

**Answer:** each SNC cluster has 10 CHAs, and an exact formula gives the CHA of a line: 7 XOR hash bits select an entry of a table with 128 entries. It predicted **all 128,000 test lines**. The 40 CHAs form an 8 x 8 grid with 24 places where no CHA is visible. Each core shares its tile with one CHA, and 8 CHAs have no usable core.

A CHA is a home agent. Each L3 slice has one. The CHA decides in which TOR a request waits ([test 10](../hbm2e/10-core-to-wpq/README.md)).

## Address to CHA

**CHA = 10 x cluster + table[h6 h5 h4 h3 h2 h1 h0]**, where the cluster is the NUMA node modulo 4. HBM2e nodes (4-7) and DDR5 nodes (0-3) use the same function.

| Hash bit | XOR of these physical address bits |
|---|---|
| h0 | 6, 13, 14, 15, 16, 17, 19, 20, 21, 22, 25, 26, 27, 29, 31, 32, 37, 39 |
| h1 | 7, 14, 15, 16, 17, 18, 20, 21, 22, 23, 26, 27, 28, 30, 32, 33, 38, 40 |
| h2 | 8, 13, 14, 18, 20, 23, 24, 25, 26, 28, 32, 33, 34, 37 |
| h3 | 9, 14, 15, 19, 21, 24, 25, 26, 27, 29, 33, 34, 35, 38 |
| h4 | 10, 15, 16, 20, 22, 25, 26, 27, 28, 30, 34, 35, 36, 39 |
| h5 | 11, 16, 17, 21, 23, 26, 27, 28, 29, 31, 35, 36, 37 |
| h6 | 12, 13, 14, 15, 16, 18, 19, 20, 21, 24, 25, 26, 28, 30, 31, 36, 38, 39, 40 |

- The table is in `logs/table.csv`. In each cluster, CHAs 0-7 have 13 entries each (10.2% of the lines) and CHAs 8-9 have 12 (9.4%).
- `cha_hash.h` has the function in C: `cha_of_address(physical, node)`.
- Without root, the physical address is hidden. Within one 2 MiB page, the bits above 20 only add a constant to the hash. A test of 128 lines is enough to find this constant.

## Placement

Each entry is CHA/core. `-` means no usable core. `.` means that we saw no CHA.

```text
    0/0      .      1/-     2/1    20/16   21/17     .     22/18
     .      3/2      .      4/3    23/19     .     24/-      .
     .      5/4      .      6/5    25/-      .     26/20     .
    7/6      .      8/7     9/-    27/21     .     28/22   29/23
   10/8    11/9      .     12/10   30/-    31/24     .     32/25
     .     13/11     .     14/-    33/26     .     34/27     .
     .     15/-      .     16/12   35/28     .     36/29     .
   17/13     .     18/14   19/15   37/30   38/-      .     39/31
```

- Nodes 0 and 4 are top left.
- Nodes 2 and 6 are top right.
- Nodes 1 and 5 are bottom left.
- Nodes 3 and 7 are bottom right.

**L3 hit latency:** a hit takes 35 ns on the core's own tile, and up to 42 ns inside the cluster. This is about 1 ns per grid step ([latency-vs-distance.pdf](latency-vs-distance.pdf)). A hit in another cluster takes 42-117 ns, 71 ns on average. The place of that cluster matters more than the distance ([latency-heatmap.pdf](latency-heatmap.pdf)):

- cluster above or below: about 52 ns
- cluster beside: 66 ns
- diagonal cluster: 95 ns

## Methodology

- **CHA of a line:** write the line 40 times and see which CHA counts the requests (`TOR_INSERTS.IA_WCILF`).
- **Hash:** the first 128 lines of a page give the table. For each higher bit, one XOR mask must fit all lines. We then check the result on 160 pages of each of the 8 nodes, with 100 random lines per page.
- **Bits above 20:** with root, the physical address of each page is known. The constants of the 1280 pages then give one equation each, for 20 unknown bits.
- **Placement:** one core reads lines of one CHA from L3. Each mesh stop counts the messages that pass it. This gives the tiles on the way, for all 32 x 40 pairs.
  - The CHA for which a core uses no mesh stop is on the tile of that core. Each core has exactly one.
  - Messages first move along a column and then along a row. So stops in the vertical counters share a column, and stops in the horizontal counters share a row.
  - Rows and columns are ordered by which stops lie between others.

| Counter (all on `uncore_cha`) | Shows |
|---|---|
| `0xb0` | vertical, request |
| `0xb1` | vertical, request (about 0.8 per load) and answer (about 1.6) |
| `0xb6` | horizontal, request |
| `0xb9` | horizontal, answer |

Umasks 1, 2, 4 and 8 are the two directions and the even and odd rings. We add all four.

## Checks

- **Address function:** we solved it from a random half of the pages. It then predicts the hash constant of all 640 others. We also solved it without one node. It then predicts all pages of that node, for each of the 8 nodes.
- **Routes:** the grid predicts 1209 and 1210 of 1248 routes exactly (97%) in the two runs. No miss lacks a stop. All have only extra stops, almost all in the two outer columns. Some messages seem to pass their row and come back.
- **Order of columns 1 and 2, and 5 and 6:** no row has a CHA in both columns of a pair. The order therefore rests on fewer routes. Latency supports it in all four clusters and both runs. A fit has an error of 0.3 ns with this order, and of about 1 ns with the columns swapped.
- **Two runs** give the same hash, table and placement.

## Limits

- The formula does not cover address bits above 40. This machine has no memory there.
- The mesh counters are **not in Intel's list** for this CPU. We infer their meaning from the routes.
- The grid shows order, not physical distance. It can be mirrored, and rows or columns without any CHA would not appear.
- Empty places can be disabled tiles, memory controllers or I/O. We cannot tell them apart.
- Which cores and CHAs are disabled differs from chip to chip. The placement is valid **only for this CPU sample**.

## Files

| File | Content |
|---|---|
| `run.sh`, `cha_map.cpp`, `solve.py`, `plot.py` | run all, measure, rebuild the grid, plot |
| `cha_hash.h` | the address function in C |
| `logs/table.csv`, `logs/hash.csv` | the same as data (`logs/bits.csv`: only the bits up to 20, found without root) |
| `logs/pages.csv` | hash constant of each tested page |
| `logs/tiles.csv` | row, column, cluster and core of each CHA |
| `logs/routes.csv`, `logs/latency.csv` | raw data of the placement |
| `logs/log.txt` | full output |
| [mesh.pdf](mesh.pdf) | the mesh, with CHAs, cores and clusters |
| [latency-heatmap.pdf](latency-heatmap.pdf) | L3 hit latency from every core to every CHA |
| [latency-vs-distance.pdf](latency-vs-distance.pdf) | the same latency against the distance in the mesh |
| `logs/run2/` | data of a second, identical run |
