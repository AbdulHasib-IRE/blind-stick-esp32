#!/bin/sh
# usage: run_e1.sh <binary> [--queue]
B=$1; Q=$2
for c in C01 C02 C03 C04 C05 C06 C07 C08 C09 C10 C11 C12 C13 C14 C15 C16; do $B e1 $c $Q 2>/dev/null; done
rm -f /tmp/nvs_c17.txt; $B e1 C17 $Q --nvs /tmp/nvs_c17.txt --phase 1 2>/dev/null; $B e1 C17 $Q --nvs /tmp/nvs_c17.txt --phase 2 2>/dev/null
for c in C18 C19 C20 C21 C22 C23 C24 C25; do $B e1 $c $Q 2>/dev/null; done
$B e1 C26 $Q --phase 1 2>/dev/null; $B e1 C26 $Q --phase 2 2>/dev/null
for c in C27 C28 C29 C30 C31 C32; do $B e1 $c $Q 2>/dev/null; done
rm -f /tmp/nvs_c33.txt; $B e1 C33 $Q --nvs /tmp/nvs_c33.txt --phase 1 2>/dev/null; $B e1 C33 $Q --nvs /tmp/nvs_c33.txt --phase 2 2>/dev/null
$B e1 C34 $Q 2>/dev/null; $B e1 C35 $Q 2>/dev/null
rm -f /tmp/nvs_c36.txt; $B e1 C36 $Q --nvs /tmp/nvs_c36.txt --phase 1 2>/dev/null; $B e1 C36 $Q --nvs /tmp/nvs_c36.txt --phase 2 2>/dev/null
