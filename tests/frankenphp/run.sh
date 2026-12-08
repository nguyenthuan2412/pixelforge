#!/usr/bin/env bash
# Many concurrent requests to FrankenPHP: every response must match the CLI (single thread), none may be slow.
#   tests/frankenphp/run.sh [rounds=5] [requests=600] [image=pixelforge:frankenphp]
set -euo pipefail
rounds=${1:-5}; requests=${2:-600}; image=${3:-pixelforge:frankenphp}
port=18080; tmp=$(mktemp -d); fail=0
trap 'docker rm -f pf-franken >/dev/null 2>&1 || true; rm -rf "$tmp"' EXIT

for r in $(seq 1 "$rounds"); do
  conc=$(( r % 2 ? 32 : 64 ))
  docker rm -f pf-franken >/dev/null 2>&1 || true
  docker run -d --name pf-franken -p $port:8080 "$image" \
    frankenphp php-server --root /app/public --listen :8080 >/dev/null
  for _ in $(seq 1 50); do curl -fs -o /dev/null "http://localhost:$port/?w=100" && break; sleep 0.2; done

  for w in 100 200 300 400; do
    docker exec pf-franken sh -c "cd /app/public && php -r '\$_GET[\"w\"]=$w; include \"index.php\";'"
  done | sort > "$tmp/ref"

  seq 1 "$requests" | awk '{ print ($1 % 4 + 1) * 100 }' \
    | xargs -P "$conc" -I{} curl -s -m 60 -w 'TIME %{time_total}\n' "http://localhost:$port/?w={}" > "$tmp/got"

  ok=$(grep -cE '^[0-9]+ [0-9a-f]{32}$' "$tmp/got" || true)
  wrong=$(grep -E '^[0-9]+ [0-9a-f]{32}$' "$tmp/got" | sort -u | comm -23 - "$tmp/ref" | wc -l)
  slow=$(awk '/^TIME/ && $2 > 5' "$tmp/got" | wc -l)
  max=$(awk '/^TIME/ { print $2 }' "$tmp/got" | sort -n | tail -1)
  printf 'round %d, %d concurrent: %d/%d ok, %d wrong, %d slower than 5s, slowest %ss\n' \
    "$r" "$conc" "$ok" "$requests" "$wrong" "$slow" "$max"
  if [ "$ok" -ne "$requests" ] || [ "$wrong" -ne 0 ] || [ "$slow" -ne 0 ]; then
    fail=1
    grep -vE '^([0-9]+ [0-9a-f]{32}|TIME .*)$' "$tmp/got" | sort | uniq -c | head -20
    docker logs pf-franken 2>&1 | tail -50
  fi
done
exit $fail
