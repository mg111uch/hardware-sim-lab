#!/usr/bin/env bash
# Stage 5 differential test: run the same disk.img + stdin on basics-OS/vm
# (software reference) and OHL CPU16 (hardware simulator). Diffs stdout,
# final registers/PC, and instruction counts; reports simulated cycles
# separately from wall-clock execution time.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OS="$ROOT/basics-OS"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

make -C "$OS" >/dev/null
make -C "$ROOT" build/differential_demo >/dev/null

CASES=(
  "golden_session:help\nls\ncat prog\nrun prog\nrun txt\nexit\n"
  "minimal_exit:exit\n"
  "error_handling:foo\nls prog\ncat\nrun foo\nhelp\nexit\n"
  "case_sensitivity:HELP\nhelp\nexit\n"
  "repeated_runs:run prog\nrun txt\nrun prog\nexit\n"
  "cat_txt:cat txt\nexit\n"
  "int4_npu_matmul:matmul\nexit\n"
  "int4_gpu_matmul:gpumatmul\nexit\n"
)

printf "%-20s %-6s %-10s %-10s %-12s %-10s\n" CASE STATUS VM_CYCLES OHL_CYCLES INSTRUCTIONS WALL_MS
for entry in "${CASES[@]}"; do
  name="${entry%%:*}"
  input="${entry#*:}"
  printf "$input" > "$TMP/stdin.txt"

  (cd "$OS" && ./vm --dump-state disk.img) < "$TMP/stdin.txt" \
      > "$TMP/vm_out.txt" 2> "$TMP/vm_state.txt"
  t0=$(date +%s%N)
  (cd "$ROOT" && ./build/differential_demo) < "$TMP/stdin.txt" \
      > "$TMP/ohl_out.txt" 2> "$TMP/ohl_state.txt"
  t1=$(date +%s%N)

  diff -u "$TMP/vm_out.txt" "$TMP/ohl_out.txt"
  # Compare final registers, PC, running flag and instruction count;
  # simulated cycle counts differ by design (VM = 1 cycle/instruction,
  # OHL = FETCH/DECODE/EXEC microcycles + BIOS work).
  sed 's/ CYCLES=[0-9]*//' "$TMP/vm_state.txt" > "$TMP/vm_cmp.txt"
  sed 's/ CYCLES=[0-9]*//' "$TMP/ohl_state.txt" > "$TMP/ohl_cmp.txt"
  diff -u "$TMP/vm_cmp.txt" "$TMP/ohl_cmp.txt"

  vm_cycles=$(sed -n 's/.*CYCLES=\([0-9]*\).*/\1/p' "$TMP/vm_state.txt")
  ohl_cycles=$(sed -n 's/.*CYCLES=\([0-9]*\).*/\1/p' "$TMP/ohl_state.txt")
  instr=$(sed -n 's/.*INSTRUCTIONS=\([0-9]*\).*/\1/p' "$TMP/vm_state.txt")
  printf "%-20s %-6s %-10s %-10s %-12s %-10s\n" \
    "$name" "OK" "$vm_cycles" "$ohl_cycles" "$instr" "$(( (t1 - t0) / 1000000 ))"
done
echo "Stage 5 differential: all ${#CASES[@]} cases OK"
