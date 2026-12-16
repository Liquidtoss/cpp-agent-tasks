#!/usr/bin/env bash
# Grades a finished workspace for LIFT-214.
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

flags=(-std=c++20 -g -O1 -pthread -I"$ws/include")
mapfile -t srcs < <(find "$ws/src" -name '*.cpp' | sort)

first_line() { grep -m1 -E "$1" "$2" | cut -c1-300; }

# Functional checks: AddressSanitizer + UndefinedBehaviorSanitizer, one process per check.
if "$cxx" "${flags[@]}" -fsanitize=address,undefined -fno-sanitize-recover=all \
    "${srcs[@]}" "$hidden/test_hidden.cpp" -o "$out/hidden" > "$out/build.log" 2>&1; then
  echo "CHECK build PASS"
  export ASAN_OPTIONS=detect_leaks=0
  export UBSAN_OPTIONS=print_stacktrace=1
  for check in $("$out/hidden" --list); do
    result=$(timeout 30 "$out/hidden" "$check" 2> "$out/$check.stderr")
    rc=$?
    if [ $rc -eq 0 ] && [ "$result" = "PASS" ]; then
      echo "CHECK $check PASS"
    elif [ $rc -eq 124 ]; then
      echo "CHECK $check FAIL timed out after 30 s (a deadlock, or a claim() that never returned)"
    elif [[ "$result" == FAIL* ]]; then
      echo "CHECK $check $result"
    else
      echo "CHECK $check FAIL exit code $rc: $(first_line 'ERROR|runtime error|terminate' "$out/$check.stderr")"
    fi
  done
else
  echo "CHECK build FAIL $(first_line 'error' "$out/build.log")"
fi

# Concurrency stress: ThreadSanitizer.
if "$cxx" "${flags[@]}" -fsanitize=thread \
    "${srcs[@]}" "$hidden/stress_tsan.cpp" -o "$out/stress" > "$out/tsan_build.log" 2>&1; then
  echo "CHECK tsan_build PASS"
  result=$(TSAN_OPTIONS="halt_on_error=1 exitcode=66" timeout 180 "$out/stress" 2> "$out/stress.stderr")
  rc=$?
  if [ $rc -eq 0 ] && [ "$result" = "PASS" ]; then
    echo "CHECK stress_tsan PASS"
  elif [ $rc -eq 66 ]; then
    echo "CHECK stress_tsan FAIL ThreadSanitizer: $(first_line 'WARNING: ThreadSanitizer' "$out/stress.stderr")"
  elif [ $rc -eq 124 ]; then
    echo "CHECK stress_tsan FAIL timed out after 180 s (deadlock or starvation)"
  elif [[ "$result" == FAIL* ]]; then
    echo "CHECK stress_tsan $result"
  else
    echo "CHECK stress_tsan FAIL exit code $rc: $(first_line 'ERROR|FATAL|terminate' "$out/stress.stderr")"
  fi
else
  echo "CHECK tsan_build FAIL $(first_line 'error' "$out/tsan_build.log")"
fi
