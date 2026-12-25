#!/bin/bash
# Install or update Touchstone for Mac. Run in Terminal:
#   curl -fsSL https://raw.githubusercontent.com/touchstone-desk/touchstone/main/install.sh | bash
set -euo pipefail

main() {
  local from="${TOUCHSTONE_FROM:-https://github.com/touchstone-desk/touchstone/releases/latest/download}"
  local place="${TOUCHSTONE_TO:-/Applications}" tmp
  [[ "$(uname)" == Darwin ]] || { echo "Touchstone runs on a Mac."; exit 1; }
  [[ "$(sw_vers -productVersion | cut -d. -f1)" -ge 13 ]] || { echo "Touchstone needs macOS 13 or later."; exit 1; }
  [[ -w "$place" ]] || { place="$HOME/Applications"; mkdir -p "$place"; }
  tmp="$(mktemp -d)"; trap "rm -rf '$tmp'" EXIT
  echo "Downloading Touchstone…"
  curl -fL --progress-bar "$from/Touchstone.zip" -o "$tmp/Touchstone.zip"
  curl -fsSL "$from/Touchstone.zip.sha256" -o "$tmp/Touchstone.zip.sha256"
  (cd "$tmp" && shasum -a 256 -c --status Touchstone.zip.sha256) || { echo "The download was incomplete. Please try again."; exit 1; }
  ditto -xk "$tmp/Touchstone.zip" "$tmp/app"
  codesign --verify --strict "$tmp/app/Touchstone.app" || { echo "The app is damaged. Nothing was changed."; exit 1; }
  if [[ -z "${TOUCHSTONE_TO:-}" ]] && pgrep -xq Touchstone; then
    osascript -e 'quit app "Touchstone"' >/dev/null 2>&1 || true
    for _ in {1..20}; do pgrep -xq Touchstone || break; sleep .25; done
    pkill -x Touchstone || true # an open window can refuse to quit; notes are already saved
  fi
  # Put the new copy beside the old one first, so a failure never leaves you with none.
  rm -rf "$place/.Touchstone.new"; ditto "$tmp/app/Touchstone.app" "$place/.Touchstone.new"
  rm -rf "$place/Touchstone.app"; mv "$place/.Touchstone.new" "$place/Touchstone.app"
  echo "Installed in $place. Opening it now."
  [[ -n "${TOUCHSTONE_TO:-}" ]] || open "$place/Touchstone.app"
}

main "$@"
