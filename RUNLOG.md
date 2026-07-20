# Experiment Run Log

Final comparisons were run inside Ubuntu WSL2, the same Linux-style environment
required by the assignment. Windows-native timing results were excluded because
host scheduling pauses produced non-network deadline misses.

## Candidate protocols

- **3+2 FEC:** three data packets and two parity packets per group; 1.73x
  overhead and 40 ms parity-formation time.
- **Pair FEC v1:** two data packets and one parity packet per group, plus a
  second parity packet for five of every six groups; six-byte header and 1.99x
  overhead.
- **Packed pair FEC v2 (selected):** two data packets and one parity packet per
  group, plus a second parity packet for eleven of every twelve groups;
  two-byte token, 1.98x overhead, and 20 ms parity-formation time.

Set `FEC_DATA_COUNT=3` in both processes to run the comparison mode. With no
setting, the selected pair-FEC mode is used.

## P1 timing benchmark

All timing modes send the same packets and therefore have the same 1.98x
overhead. They differ only in when P1 enters the relay:

- `delayed`: after the next systematic frame, for burst diversity.
- `immediate`: directly after P0, for maximum deadline margin.
- `hybrid`: immediate for two out of three groups and delayed for the rest.

| Timing | Profile | Seed | Duration | Delay | Misses | Miss rate | Result |
|---|---|---:|---:|---:|---:|---:|---|
| Delayed | B | 1 | 10 s | 95 ms | 5 / 500 | 1.00% | VALID |
| Immediate | B | 1 | 10 s | 95 ms | 0 / 500 | 0.00% | VALID |
| Hybrid | B | 1 | 10 s | 95 ms | 7 / 500 | 1.40% | INVALID |
| Immediate | B | 2 | 10 s | 95 ms | 0 / 500 | 0.00% | VALID |
| Immediate | B | 3 | 10 s | 95 ms | 0 / 500 | 0.00% | VALID |
| Immediate | B | 1 | 10 s | 80 ms | 12 / 500 | 2.40% | INVALID |
| Immediate | B | 2 | 10 s | 80 ms | 6 / 500 | 1.20% | INVALID |
| Immediate | B | 1 | 10 s | 85 ms | 4 / 500 | 0.80% | VALID |
| Immediate | B | 2 | 10 s | 85 ms | 4 / 500 | 0.80% | VALID |
| Immediate | B | 1 | 30 s | 85 ms | 11 / 1500 | 0.73% | VALID |
| Immediate | B | 2 | 30 s | 85 ms | 15 / 1500 | 1.00% | VALID |
| Immediate | B | 1 | 30 s | 90 ms | 4 / 1500 | 0.27% | VALID |
| Immediate | B | 2 | 30 s | 90 ms | 6 / 1500 | 0.40% | VALID |
| Immediate | B | 3 | 10 s | 90 ms | 1 / 500 | 0.20% | VALID |
| Immediate | A | 1 | 10 s | 45 ms | 2 / 500 | 0.40% | VALID |
| Immediate | A | 2 | 10 s | 45 ms | 3 / 500 | 0.60% | VALID |
| Immediate | A | 1 | 10 s | 50 ms | 2 / 500 | 0.40% | VALID |
| Immediate | A | 2 | 10 s | 50 ms | 3 / 500 | 0.60% | VALID |
| Immediate | A | 1 | 30 s | 50 ms | 7 / 1500 | 0.47% | VALID |
| Delayed | C burst | 1 | 10 s | 120 ms | 3 / 500 | 0.60% | VALID |
| Immediate | C burst | 1 | 10 s | 120 ms | 2 / 500 | 0.40% | VALID |
| Hybrid | C burst | 1 | 10 s | 120 ms | 3 / 500 | 0.60% | VALID |
| Delayed | C burst | 2 | 10 s | 120 ms | 6 / 500 | 1.20% | INVALID |
| Immediate | C burst | 2 | 10 s | 120 ms | 6 / 500 | 1.20% | INVALID |

Immediate timing is selected. It lowered the robust profile-B point from
100 ms to 90 ms and did not regress either tested burst seed. Although 85 ms
passed, seed 2 sat exactly on the 1% cap, so 90 ms supplies needed margin.

## Packed-header delayed-timing results

| Mode | Profile | Seed | Duration | Delay | Misses | Miss rate | Overhead | Result |
|---|---|---:|---:|---:|---:|---:|---:|---|
| Pair v2 | A | 1 | 10 s | 60 ms | 1 / 500 | 0.20% | 1.98x | VALID |
| Pair v2 | A | 1 | 30 s | 60 ms | 1 / 1500 | 0.07% | 1.98x | VALID |
| Pair v2 | B | 1 | 10 s | 95 ms | 5 / 500 | 1.00% | 1.98x | VALID |
| Pair v2 | B | 2 | 10 s | 95 ms | 2 / 500 | 0.40% | 1.98x | VALID |
| Pair v2 | B | 1 | 30 s | 95 ms | 16 / 1500 | 1.07% | 1.98x | INVALID |
| Pair v2 | B | 1 | 10 s | 100 ms | 1 / 500 | 0.20% | 1.98x | VALID |
| Pair v2 | B | 3 | 10 s | 100 ms | 0 / 500 | 0.00% | 1.98x | VALID |
| Pair v2 | B | 1 | 30 s | 100 ms | 10 / 1500 | 0.67% | 1.98x | VALID |
| Pair v2 | B | 2 | 30 s | 100 ms | 2 / 1500 | 0.13% | 1.98x | VALID |

For 1500 frames, v2 sent 2937 packets of 162 bytes: 475,794 relay
bytes divided by 240,000 raw payload bytes equals 1.982475x. A prefix-budget
check found no bandwidth-cap violation for any complete-group prefix through
1999 groups.

## Earlier comparison results

| Mode | Profile | Seed | Duration | Delay | Misses | Miss rate | Overhead | Result |
|---|---|---:|---:|---:|---:|---:|---:|---|
| Pair | A | 1 | 10 s | 50 ms | 8 / 500 | 1.60% | 1.99x | INVALID |
| Pair | A | 2 | 10 s | 50 ms | 7 / 500 | 1.40% | 1.99x | INVALID |
| Pair | A | 1 | 10 s | 60 ms | 0 / 500 | 0.00% | 1.99x | VALID |
| Pair | A | 2 | 10 s | 60 ms | 2 / 500 | 0.40% | 1.99x | VALID |
| Pair | A | 3 | 10 s | 60 ms | 0 / 500 | 0.00% | 1.99x | VALID |
| Pair | A | 1 | 30 s | 60 ms | 2 / 1500 | 0.13% | 1.99x | VALID |
| Pair | A | 2 | 30 s | 60 ms | 2 / 1500 | 0.13% | 1.99x | VALID |
| Pair | B | 1 | 10 s | 90 ms | 9 / 500 | 1.80% | 1.99x | INVALID |
| Pair | B | 2 | 10 s | 90 ms | 3 / 500 | 0.60% | 1.99x | VALID |
| Pair | B | 1 | 10 s | 95 ms | 7 / 500 | 1.40% | 1.99x | INVALID |
| Pair | B | 2 | 10 s | 95 ms | 0 / 500 | 0.00% | 1.99x | VALID |
| Pair | B | 1 | 10 s | 100 ms | 4 / 500 | 0.80% | 1.99x | VALID |
| Pair | B | 2 | 10 s | 100 ms | 0 / 500 | 0.00% | 1.99x | VALID |
| Pair | B | 3 | 10 s | 100 ms | 0 / 500 | 0.00% | 1.99x | VALID |
| Pair | B | 4 | 10 s | 100 ms | 0 / 500 | 0.00% | 1.99x | VALID |
| Pair | B | 1 | 30 s | 100 ms | 6 / 1500 | 0.40% | 1.99x | VALID |
| Pair | B | 2 | 30 s | 100 ms | 2 / 1500 | 0.13% | 1.99x | VALID |
| 3+2 | A | 1 | 10 s | 60 ms | 3 / 500 | 0.60% | 1.73x | VALID |
| 3+2 | B | 1 | 10 s | 100 ms | 5 / 500 | 1.00% | 1.73x | VALID |
| 3+2 | B | 2 | 10 s | 100 ms | 4 / 500 | 0.80% | 1.73x | VALID |
| 3+2 | B | 3 | 10 s | 100 ms | 5 / 500 | 1.00% | 1.73x | VALID |
| 3+2 | B | 1 | 30 s | 100 ms | 19 / 1500 | 1.27% | 1.73x | INVALID |

## Decision

Packed pair FEC v2 with immediate P1 timing is the selected default. The 3+2
candidate failed the full profile-B run at 100 ms. Packed pair v2 with delayed
timing needed 100 ms for reliable margin, while immediate timing passed full
profile-B runs at 90 ms with 0.27% and 0.40% misses. The tested grading delay
is now **90 ms**; profile A independently passes a full run at 50 ms.

## Design changes

1. Reduced the FEC block from three data frames to two, cutting parity formation
   from 40 ms to 20 ms.
2. Sent `P0 = D0 XOR D1` for every pair.
3. Packed group and symbol identity into one two-byte network-order token,
   reducing every relay packet from 166 to 162 bytes.
4. Assigned the token's low two bits to D0, D1, P0, or P1 and its upper
   fourteen bits to the group number.
5. Increased independent `P1 = D0 XOR 2*D1` coverage from 5/6 to 11/12.
6. Reserved group zero as under-protected, then omitted exactly one P1 from
   each following twelve-group block; a mixed block index changes the omitted
   position while the reserve guarantees that every prefix stays under 2x.
7. Made P1 release selectable as immediate, delayed, or hybrid for controlled
   latency-versus-burst-diversity testing.
8. Kept the previous 3+2 implementation selectable for controlled comparison.
9. Added protection for an incomplete final pair by retransmitting its lone
   systematic frame.
10. Benchmarked delayed, immediate, and hybrid P1 release; selected immediate
    release because it reduced the robust B delay by 10 ms without a measured
    burst-profile regression.

## Final submission verification

The final six-file submission inlines its protocol and socket helpers into
`sender.c` and `receiver.c`, so it has no unsubmitted header dependency. A clean
WSL build completed with `-O2 -Wall -Wextra -std=c11` and no warnings. The
post-inlining 30-second profile-B run at 90 ms and seed 1 reproduced exactly
4/1500 misses (0.27%), 475,794 relay bytes (1.98x), zero feedback bytes, and a
VALID verdict.

## Known limits

- The tested synthetic Gilbert-Elliott burst profile reached 1.20% on seed 2
  even at 120 ms, so sufficiently long correlated loss still breaks Pair v2.
- Delay spikes beyond the configured playout deadline remain misses even when
  the necessary symbols eventually arrive.
- A wider seed sweep would increase confidence, but no unrecorded result is
  claimed in this submission.
