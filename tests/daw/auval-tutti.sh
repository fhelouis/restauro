#!/bin/bash
# FCP RESTAURO: auval su RESTAURO e sui 14 moduli staccati. Dal Terminale: bash tests/daw/auval-tutti.sh
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
cd "$(dirname "$0")/../.."; mkdir -p tests/daw/out
for s in Rstr RsCp RsCk RsCr RsHm RsPl RsNs RsRv RsBr RsEs RsMo RsTn RsLv RsPs RsWd; do
  auval -v aufx $s Fcpl > "tests/daw/out/auval-$s.txt" 2>&1 && r=PASS || r=FAIL
  grep -q "AU VALIDATION SUCCEEDED" "tests/daw/out/auval-$s.txt" || r=FAIL
  echo "auval $s $r $(grep -m1 'AU Name' "tests/daw/out/auval-$s.txt")"
done
