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

# AddressSanitizer + UndefinedBehaviorSanitizer, one process per check.
if ! "$cxx" -std=c++20 -g -O1 -I"$ws/include" -fsanitize=address,undefined -fno-sanitize-recover=all \
    "${srcs[@]}" "$hidden/test_hidden.cpp" -o "$out/hidden" > "$out/build.log" 2>&1; then
  echo "CHECK build FAIL $(first_line 'error|undefined reference' "$out/build.log")"
  exit 0
fi
echo "CHECK build PASS"
export ASAN_OPTIONS=detect_leaks=0:detect_stack_use_after_return=1
export UBSAN_OPTIONS=print_stacktrace=1
for check in $("$out/hidden" --list); do
  result=$(timeout 20 "$out/hidden" "$check" 2> "$out/$check.stderr")
  rc=$?
  if [ $rc -eq 0 ] && [ "$result" = "PASS" ]; then
    echo "CHECK $check PASS"
  elif [ $rc -eq 124 ]; then
    echo "CHECK $check FAIL timed out after 20 s"
  elif [[ "$result" == FAIL* ]]; then
    echo "CHECK $check $(head -1 <<< "$result")"
  else
    echo "CHECK $check FAIL exit code $rc: $(first_line 'ERROR|runtime error|terminate' "$out/$check.stderr")"
  fi
done
