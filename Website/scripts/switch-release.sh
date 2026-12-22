#!/usr/bin/env bash
# Puts an already built image live without a gap, on the server:
#   switch-release.sh <tag>      (image range-website:<tag>)
# Starts it in the idle colour beside the live one, waits until it is healthy,
# and only then stops the live one, which finishes its requests first. If the
# new one never becomes healthy the live one is not touched. The old container
# stays, stopped, so `switch-release.sh --back` can return to it.
# Then every other release is deleted, its image and its folder in RELEASES:
# only the live one and the one before it are kept. `--prune` does that alone,
# and `--prune --dry-run` only says what it would delete.
# COMPOSE (the compose file) and SITE (checked at the end) can be overridden.
set -euo pipefail

compose="${COMPOSE:-/opt/range/Website/compose.yaml}"
project="${PROJECT:-website}"
site="${SITE:-https://rangelang.org}"
releases="${RELEASES:-/opt/range/releases}"
container() { echo "$project-website-$1-1"; }
running() { [ "$(docker inspect -f '{{.State.Running}}' "$(container "$1")" 2>/dev/null)" = true ]; }
healthy() {
  for _ in $(seq 1 60); do
    docker exec "$(container "$1")" bun -e "const r = await fetch('http://127.0.0.1:3000/health'); if (!r.ok) process.exit(1)" >/dev/null 2>&1 && return 0
    sleep 1
  done
  return 1
}

# Deletes the releases that are neither colour's. Kept as well: what was built
# after the live one (someone may be about to switch to it), and a folder
# something running has mounted (Caddy's Caddyfile lies in one).
prune() {
  local dry="" live_image live_built keep mounts tag built folder name
  [ "${1:-}" = --dry-run ] && dry=yes
  live_image=""
  for colour in blue green; do
    running "$colour" && live_image="$(docker inspect -f '{{.Config.Image}}' "$(container "$colour")")"
  done
  case "$live_image" in range-website:?*) ;; *) echo "no live release: nothing deleted" >&2; return 1 ;; esac
  live_built="$(date -d "$(docker image inspect -f '{{.Created}}' "$live_image")" +%s)" || return 1
  keep=" "
  for colour in blue green; do
    name="$(docker inspect -f '{{.Config.Image}}' "$(container "$colour")" 2>/dev/null)" && keep="$keep${name#range-website:} "
  done
  mounts="$(docker ps -q | xargs docker inspect -f '{{range .Mounts}}{{println .Source}}{{end}}')" || return 1
  for tag in $(docker images range-website --format '{{.Tag}}'); do
    case "$keep" in *" $tag "*) continue ;; esac
    [ "$tag" = "<none>" ] && continue
    built="$(date -d "$(docker image inspect -f '{{.Created}}' "range-website:$tag")" +%s)" || continue
    if [ "$built" -gt "$live_built" ]; then keep="$keep$tag "; continue; fi
    if [ -n "$dry" ]; then echo "would delete image range-website:$tag"; else docker rmi "range-website:$tag" >/dev/null || true; fi
  done
  for folder in "$releases"/*/; do
    folder="${folder%/}"
    name="${folder##*/}"
    [ -d "$folder" ] || continue
    case "$keep" in *" $name "*) continue ;; esac
    case "$mounts" in *"$folder/"*) continue ;; esac
    # One without an image yet may be a release on its way here.
    [ "$(stat -c %Y "$folder")" -gt "$live_built" ] && continue
    if [ -n "$dry" ]; then echo "would delete folder $folder"; else rm -rf -- "$folder"; fi
  done
  if [ -n "$dry" ]; then echo "keeps:$keep"; return; fi
  docker image prune -f >/dev/null || true
  docker builder prune -f --filter until=24h >/dev/null || true
  echo "kept:$keep($(df -h --output=avail / | tail -1 | tr -d ' ') free)"
}

if [ "${1:-}" = --prune ]; then prune "${2:-}"; exit; fi
[ $# -eq 1 ] || { echo "usage: switch-release.sh <tag> | --back | --prune [--dry-run]" >&2; exit 2; }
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
# Not after going back: the release gone back from may be mended.
if [ "$1" != --back ]; then prune || echo "old releases were not deleted" >&2; fi
