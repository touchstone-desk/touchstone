#!/bin/bash
# Put the built app where a release picks it up.
set -euo pipefail
cd "$(dirname "$0")"; mkdir -p release; rm -f release/Touchstone.zip*
ditto -ck --keepParent build/Touchstone.app release/Touchstone.zip
cd release; shasum -a 256 Touchstone.zip > Touchstone.zip.sha256
