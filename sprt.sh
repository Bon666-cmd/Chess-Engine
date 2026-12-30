#!/usr/bin/env bash
# Dùng: ./sprt.sh <CờĐangTest> [các cờ đã pass...]
# Ví dụ: ./sprt.sh UseNMP UseAspiration UsePVS
set -euo pipefail
NEW=$1; shift
ENGINE=${ENGINE:-./build/engine}
BOOK=${BOOK:-8moves_v3.pgn}
kept=()
for o in "$@"; do kept+=("option.$o=true"); done

fastchess \
  -engine cmd="$ENGINE" name="new_$NEW" ${kept[@]+"${kept[@]}"} "option.$NEW=true" \
  -engine cmd="$ENGINE" name=base ${kept[@]+"${kept[@]}"} \
  -each proto=uci tc=8+0.08 option.Hash=16 \
  -openings file="$BOOK" format="${BOOK##*.}" order=random \
  -repeat -rounds 20000 -concurrency "${CONC:-4}" -recover \
  -sprt elo0=0 elo1=5 alpha=0.05 beta=0.05 \
  -pgnout file="sprt_$NEW.pgn"
