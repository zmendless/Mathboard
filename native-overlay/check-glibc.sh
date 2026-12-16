#!/usr/bin/env bash
# check-glibc.sh BINARY MAX: fails (and removes BINARY) if it needs a glibc newer than MAX;
# otherwise prints the newest glibc it needs and the libraries it loads.
set -euo pipefail
bin="$1" max="$2"
newest="$(objdump -T "$bin" | grep -o 'GLIBC_[0-9.]*' | sed 's/GLIBC_//' | sort -uV | tail -1)"
if [[ "$(printf '%s\n%s\n' "$newest" "$max" | sort -V | tail -1)" != "$max" ]]; then
  echo "$bin needs glibc $newest, newer than $max: it won't run on Pardus"
  objdump -T "$bin" | grep -E "GLIBC_($newest)\b" | awk '{print "  " $NF}'
  mv -f "$bin" "$bin.rejected"
  exit 1
fi
libs="$(readelf -d "$bin" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | tr '\n' ' ')"
echo "ok: $bin needs glibc $newest or newer; loads $libs"
