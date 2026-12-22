#!/usr/bin/env bash
# Turns Clear Text on and off safely.
#   clear-text.sh on       build for the Hyprland you have now, then load it
#   clear-text.sh off      unload it; windows are solid again
#   clear-text.sh start    for autostart: loads the last build, unless the previous session crashed with it on
#   clear-text.sh status   on, off, or held back after a crash
set -uo pipefail
HERE="$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)"
STATE="${CT_STATE:-$HOME/.local/state/clear-text}"; CRASHES="${CT_CRASHES:-$HOME/.cache/hyprland}"
session="${HYPRLAND_INSTANCE_SIGNATURE:-}"
[[ -n $session ]] || { echo "Run this inside a Hyprland session." >&2; exit 1; }
loaded() { hyprctl plugin list 2>/dev/null | grep -q 'Plugin hypr-clear-text '; }
say() { echo "$1"; command -v notify-send >/dev/null && notify-send "Clear Text" "$1"; return 0; }
version() { hyprctl version | grep -oE '[0-9a-f]{40}' | head -1; }
# "running" holds the session that last loaded it. Another session, and a crash report newer than that = it was on during a crash.
crashed() {
  [[ -f $STATE/running && $(<"$STATE/running") != "$session" ]] || return 1
  [[ -n $(find "$CRASHES" -maxdepth 1 -name 'hyprlandCrashReport*.txt' -newer "$STATE/running" 2>/dev/null | head -1) ]]
}
load() { # FILE
  echo "$session" >"$STATE/running" # before loading: a crash while loading counts too
  local answer; answer=$(hyprctl plugin load "$1" 2>&1)
  loaded || { rm -f "$STATE/running"; say "Clear Text did not load: ${answer:-no answer}"; exit 1; }
}
mkdir -p "$STATE"
case "${1:-}" in
  on)
    loaded && { echo "Clear Text is already on."; exit 0; }
    file=$(make -s -C "$HERE" install) && [[ -f $file ]] || { echo "It did not build. See the README, \"If something goes wrong\"." >&2; exit 1; }
    rm -f "$STATE/held"; load "$file"; printf '%s\n%s\n' "$(version)" "$file" >"$STATE/build"; echo "Clear Text is on." ;;
  off)
    if loaded; then
      while read -r file; do hyprctl plugin unload "$file" >/dev/null; done < <(tail -n +2 "$STATE/build" 2>/dev/null)
      loaded && { echo "It is still loaded; log out and in to remove it." >&2; exit 1; }
    fi
    rm -f "$STATE/running"; echo "Clear Text is off." ;;
  start)
    loaded && exit 0
    [[ -f $STATE/build ]] || { echo "Turn it on once first: clear-text.sh on" >&2; exit 1; }
    if [[ -f $STATE/held ]] || crashed; then
      [[ -f $STATE/held ]] || say "The last session crashed while Clear Text was on, so it stays off. To try again: clear-text.sh on"
      touch "$STATE/held"; exit 0
    fi
    { read -r built; read -r file; } <"$STATE/build"
    [[ $built == "$(version)" && -f $file ]] || { say "Hyprland was updated, so Clear Text stays off. To build it again: clear-text.sh on"; exit 0; }
    load "$file" ;;
  status) if loaded; then echo on; elif [[ -f $STATE/held ]] || crashed; then echo "off, held back after a crash"; else echo off; fi ;;
  *) echo "Use on, off, start or status." >&2; exit 2 ;;
esac
