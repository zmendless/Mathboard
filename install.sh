#!/bin/sh
set -e

URL=https://github.com/zmendless/Mathboard/releases/latest/download

say() { printf '\n\033[1m%s\033[0m\n' "$1"; }

if [ "$(uname -m)" != x86_64 ]; then
  say "Mathboard for Linux needs a 64-bit Intel or AMD computer. You can use it in your browser instead: https://zmendless.github.io/Mathboard/"
  exit 1
fi

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

if command -v apt-get >/dev/null 2>&1 && command -v sudo >/dev/null 2>&1; then
  say "Downloading Mathboard (about 300 MB)…"
  curl -fL --progress-bar -o "$tmp/Mathboard.deb" "$URL/Mathboard.deb"
  chmod 755 "$tmp"
  chmod 644 "$tmp/Mathboard.deb"
  say "Installing. Your computer may ask for your password."
  sudo apt-get install -y -qq "$tmp/Mathboard.deb" >/dev/null
  start=/opt/Mathboard/mathboard
else
  dir="${XDG_DATA_HOME:-$HOME/.local/share}/mathboard"
  mkdir -p "$dir"
  say "Downloading Mathboard (about 370 MB)…"
  curl -fL --progress-bar -o "$tmp/Mathboard.AppImage" "$URL/Mathboard.AppImage"
  chmod +x "$tmp/Mathboard.AppImage"
  mv "$tmp/Mathboard.AppImage" "$dir/Mathboard.AppImage"
  start="$dir/Mathboard.AppImage"
  if ! { ldconfig -p 2>/dev/null || true; } | grep -q 'libfuse\.so\.2'; then
    say "Almost done: Mathboard needs FUSE 2, which your system doesn't have yet. Install the package called fuse2 or libfuse2, then open Mathboard from your apps."
    exit 0
  fi
fi

if command -v setsid >/dev/null 2>&1; then
  setsid "$start" >/dev/null 2>&1 < /dev/null &
else
  nohup "$start" >/dev/null 2>&1 < /dev/null &
fi

say "Mathboard is installed and opening now. Next time, open it from your apps."
