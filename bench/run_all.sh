#!/bin/sh
# Regenerates every bench result file in ../results. Fixed seeds: the same seed gives every build the same inputs.
# Run build_all.sh first. The full set takes several hours on two cores; each block can also be run alone.
cd "$(dirname "$0")"; R=../results; mkdir -p $R
D=./out/design
./run_e1.sh ./out/design --queue > $R/e1_design.csv
for a in abl_D1 abl_D2 abl_D3 abl_D5 abl_D6; do ./run_e1.sh ./out/$a --queue > $R/e1_$a.csv; done
./run_e1.sh ./out/design > $R/e1_abl_D4.csv
: > $R/e2.csv
for s in 1 2 3 4 5 6 7 8 9 10; do
  $D e2 --queue --seed $s --trials 40 --build design 2>/dev/null >> $R/e2.csv
  $D e2 --queue --seed $s --trials 40 --build single --single 2>/dev/null >> $R/e2.csv
done
: > $R/e2_sens.csv
for s in 1 2 3 4 5; do
  for sc in 1200 4800; do $D e2 --queue --seed $s --trials 40 --build single_scan$sc --single --scan $sc 2>/dev/null >> $R/e2_sens.csv; $D e2 --queue --seed $s --trials 40 --build design_scan$sc --scan $sc 2>/dev/null >> $R/e2_sens.csv; done
  for tl in 500 3000; do $D e2 --queue --seed $s --trials 40 --build single_tls$tl --single --tls $tl 2>/dev/null >> $R/e2_sens.csv; $D e2 --queue --seed $s --trials 40 --build design_tls$tl --tls $tl 2>/dev/null >> $R/e2_sens.csv; done
  for ad in 30 200; do $D e2 --queue --seed $s --trials 40 --build design_adc$ad --adc $ad 2>/dev/null >> $R/e2_sens.csv; done
done
: > $R/e3.csv
for s in 1 2 3 4 5 6 7 8 9 10; do
  $D e3 --queue --seed $s --trials 40 --build design 2>/dev/null >> $R/e3.csv
  ./out/abl_deb e3 --queue --seed $s --trials 40 --build no_debounce 2>/dev/null >> $R/e3.csv
done
: > $R/e5.csv
for s in 1 2 3 4 5 6 7 8 9 10; do
  $D e5 --queue --seed $s --trials 15 --build design 2>/dev/null >> $R/e5.csv
  ./out/abl_D1 e5 --queue --seed $s --trials 15 --build no_hazard_first 2>/dev/null >> $R/e5.csv
done
: > $R/e8.csv
for s in 1 2 3 4 5; do $D e8 --queue --seed $s --build design 2>/dev/null >> $R/e8.csv; done
$D e8 --queue --seed 1 --build design_adc200 --adc 200 2>/dev/null | grep '^E8,' >> $R/e8.csv
: > $R/e6.csv
for s in 1 2 3 4 5; do $D e6 --queue --seed $s --days 6 --build design 2>/dev/null >> $R/e6.csv; done

: > $R/e4.csv
for s in 1 2 3 4 5 6 7 8 9 10; do
  for o in 30 120 600 1800 7200; do
    $D e4 --queue --seed $s --par $o --hours 6 --build design 2>/dev/null >> $R/e4.csv
    ./out/abl_sf e4 --queue --seed $s --par $o --hours 6 --build no_store 2>/dev/null >> $R/e4.csv
    ./out/abl_fifo e4 --queue --seed $s --par $o --hours 6 --build plain_fifo 2>/dev/null >> $R/e4.csv
  done
  $D e4 --queue --seed $s --par 120 --hours 6 --loss 0.05 --build design_loss 2>/dev/null >> $R/e4.csv
  $D e4 --queue --seed $s --par 120 --hours 6 --loss 0.05 --nodedupe --build no_dedupe_loss 2>/dev/null >> $R/e4.csv
done
# extension added after the main grid: 30 more seeds of the design for the equivalence estimate of the latency experiment
: > $R/e2_ext_1.csv; : > $R/e2_ext_2.csv
for s in 11 13 15 17 19 21 23 25 27 29 31 33 35 37 39; do $D e2 --queue --seed $s --trials 40 --build design 2>/dev/null >> $R/e2_ext_1.csv; done
for s in 12 14 16 18 20 22 24 26 28 30 32 34 36 38 40; do $D e2 --queue --seed $s --trials 40 --build design 2>/dev/null >> $R/e2_ext_2.csv; done
