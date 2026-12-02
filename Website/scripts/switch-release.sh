#!/usr/bin/env bash
# Puts an already built image live without a gap, on the server:
#   switch-release.sh <tag>      (image range-website:<tag>)
# Starts it in the idle colour beside the live one, waits until it is healthy,
# and only then stops the live one, which finishes its requests first. If the
# new one never becomes healthy the live one is not touched. The old container
# stays, stopped, so `switch-release.sh --back` can return to it.
# COMPOSE (the compose file) and SITE (checked at the end) can be overridden.
set -euo pipefail

compose="${COMPOSE:-/opt/range/Website/compose.yaml}"
project="${PROJECT:-website}"
site="${SITE:-https://rangelang.org}"
container() { echo "$project-website-$1-1"; }
running() { [ "$(docker inspect -f '{{.State.Running}}' "$(container "$1")" 2>/dev/null)" = true ]; }
healthy() {
  for _ in $(seq 1 60); do
    docker exec "$(container "$1")" bun -e "const r = await fetch('http://127.0.0.1:3000/health'); if (!r.ok) process.exit(1)" >/dev/null 2>&1 && return 0
    sleep 1
  done
  return 1
}

[ $# -eq 1 ] || { echo "usage: switch-release.sh <tag> | --back" >&2; exit 2; }
live=none
running blue && live=blue
if running green; then
  [ "$live" = none ] || { echo "both colours are running: stop the one that should not be live first" >&2; exit 1; }
  live=green
fi
next=blue; [ "$live" = blue ] && next=green

if [ "$1" = --back ]; then
  docker start "$(container "$next")" >/dev/null
else
  docker image inspect "range-website:$1" >/dev/null
  RANGE_WEBSITE_TAG="$1" docker compose -p "$project" -f "$compose" up -d --no-deps --no-build --force-recreate "website-$next"
fi
if ! healthy "$next"; then
  echo "$next did not become healthy; $live is still live" >&2
  docker logs --tail 20 "$(container "$next")" >&2 || true
  docker stop "$(container "$next")" >/dev/null
  exit 1
fi
sleep 5 # Caddy looks every 2 s: let it see the new one before the old one goes
if [ "$live" != none ]; then docker stop "$(container "$live")" >/dev/null; fi
sleep 1
if ! curl -fsS -o /dev/null --max-time 15 "$site/health"; then
  echo "$site does not answer from $next" >&2
  if [ "$live" != none ]; then
    docker start "$(container "$live")" >/dev/null
    healthy "$live" && docker stop "$(container "$next")" >/dev/null
    echo "back on $live" >&2
  fi
  exit 1
fi
echo "live: $next ($(docker inspect -f '{{.Config.Image}}' "$(container "$next")")), before: $live"
