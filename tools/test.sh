#!/bin/sh
# Run the low-level test image of tools/build-tests.sh in QEMU or on a phone, see --help.
set -eu
HOST="$(dirname "$0")/../tests/host"
pnpm --dir "$HOST" install --frozen-lockfile --silent >&2
exec node "$HOST/src/main.ts" "$@"
