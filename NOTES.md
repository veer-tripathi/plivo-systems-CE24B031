The selected sender uses a low-latency systematic pair code over GF(256).
Every two source frames produce `P0 = D0 XOR D1`, and eleven of every twelve pairs also produce the independent parity `P1 = D0 XOR 2*D1`.
Any two received symbols recover a protected pair, while the occasional three-symbol pair still recovers any single erasure.
Original frames are sent immediately, so surviving data pays no FEC formation delay.
The second parity is sent immediately after P0 for maximum deadline margin, while its omitted position is spread between twelve-group blocks.
The receiver deduplicates, reorders, and solves missing data with Gaussian elimination over GF(256).
The two-byte token packs a fourteen-bit group number and two-bit symbol identity, giving a measured 1.98x overhead with no feedback traffic.
Full WSL runs passed profile A at 50 ms with 0.47% misses and profile B at 90 ms with 0.27% and 0.40% misses.
Grade at 90 ms based on the supplied profiles and retain `FEC_P1_TIMING=delayed` only as a burst-diversity experiment.
Long bursts, delay spikes beyond 90 ms, three losses in a protected pair, or two losses in an under-protected pair can still cause misses.
