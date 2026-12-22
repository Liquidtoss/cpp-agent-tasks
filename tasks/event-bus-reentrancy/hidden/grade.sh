#!/usr/bin/env bash
# Grades a finished workspace.
#
# Usage: grade.sh <workspace> <hidden dir> <scratch dir>
# Prints one line per check: "CHECK <name> PASS" or "CHECK <name> FAIL <reason>".
# The harness adds the protected-files check and marks any check that isn't
# reported here as failed.
set -u
ws=$1
hidden=$2
out=$3
cxx=${CXX:-g++}
mkdir -p "$out"

mapfile -t srcs < <(find "$ws/src" -name '*.cpp' | sort)
first_line() { grep -m1 -E "$1" "$2" | cut -c1-300; }

# ThreadSanitizer, for the checks that use threads. Builds in the background.
"$cxx" -std=c++20 -g -O1 -pthread -I"$ws/include" -fsanitize=thread \
    "${srcs[@]}" "$hidden/test_hidden.cpp" -o "$out/hidden_tsan" > "$out/tsan_build.log" 2>&1 &
tsan_build=$!

# AddressSanitizer + UndefinedBehaviorSanitizer, one process per check.
if ! "$cxx" -std=c++20 -g -O1 -pthread -I"$ws/include" -fsanitize=address,undefined -fno-sanitize-recover=all \
    "${srcs[@]}" "$hidden/test_hidden.cpp" -o "$out/hidden" > "$out/build.log" 2>&1; then
  echo "CHECK build FAIL $(first_line 'error|undefined reference' "$out/build.log")"
  wait "$tsan_build"
  exit 0
fi
echo "CHECK build PASS"
export ASAN_OPTIONS=detect_leaks=0:detect_stack_use_after_return=1
export UBSAN_OPTIONS=print_stacktrace=1
# run <program> <check> <result name>
run() {
  local result rc
  result=$(timeout 20 "$1" "$2" 2> "$out/$3.stderr")
  rc=$?
  if [ $rc -eq 0 ] && [ "$result" = "PASS" ]; then
    echo "CHECK $3 PASS"
  elif [ $rc -eq 124 ]; then
    echo "CHECK $3 FAIL timed out after 20 s"
  elif [[ "$result" == FAIL* ]]; then
    echo "CHECK $3 $(head -1 <<< "$result")"
  else
    echo "CHECK $3 FAIL exit code $rc: $(first_line 'ERROR|WARNING: ThreadSanitizer|runtime error|terminate' "$out/$3.stderr")"
  fi
}
for check in $("$out/hidden" --list); do run "$out/hidden" "$check" "$check"; done

if ! wait "$tsan_build"; then
  echo "CHECK tsan_threads FAIL $(first_line 'error|undefined reference' "$out/tsan_build.log")"
  exit 0
fi
export TSAN_OPTIONS="halt_on_error=1 exitcode=66"
for check in reset_waits_for_other_thread reset_waits_after_an_exception handlers_reset_each_other \
    waiting_reset_blocks_nobody bus_destructor_waits handler_destroys_bus_used_by_other_thread hammer; do
  line=$(run "$out/hidden_tsan" "$check" "tsan_$check")
  if [[ "$line" != *" PASS" ]]; then
    echo "CHECK tsan_threads FAIL $check: ${line#* FAIL }"
    exit 0
  fi
done
echo "CHECK tsan_threads PASS"
