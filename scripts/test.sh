#!/bin/sh
set -eu

ROOT=$(CDPATH='' cd "$(dirname "$0")/.." && pwd -P)
cd "$ROOT"
python3 -m unittest discover -s tests
for script in extensions/weread-voyage/waf/*.js; do
    node --check "$script"
done
node --test tests/*.js
python3 scripts/build_package.py --check
