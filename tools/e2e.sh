#!/bin/sh
# Run the user scenarios in QEMU, see --help.
set -eu
HOST="$(dirname "$0")/../tests/host"
pnpm --dir "$HOST" install --frozen-lockfile --silent >&2
exec node "$HOST/src/e2e.ts" "$@"
