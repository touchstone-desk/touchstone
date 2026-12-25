#!/bin/bash
# Make the two files a release needs.
set -euo pipefail
cd "$(dirname "$0")/build"
rm -f Touchstone.zip*; ditto -ck --keepParent Touchstone.app Touchstone.zip
shasum -a 256 Touchstone.zip > Touchstone.zip.sha256
