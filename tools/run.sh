#!/bin/sh
# Boot a simba fullflash in pmb887x-emu as the board it was built for (BOARD, tools/board.sh); USART0 goes to the
# given file, to stdio or to a new pseudo terminal (pty).
set -eu
. "$(dirname "$0")/board.sh"
FLASH="${1:?usage: run.sh FULLFLASH [SERIAL_LOG] [EMU_ARG...]}"
SERIAL="${2:-stdio}"
[ $# -ge 2 ] && shift 2 || shift 1
EMU="${PMB887X_EMU:-$HOME/dev/sie/pmb887x-emu/build/pmb887x-emu}"
case "$SERIAL" in stdio|pty) ;; *) SERIAL="file:$SERIAL" ;; esac
exec "$EMU" --device "${SIMBA_BOARD_CONFIG:-$BOARD}" --fullflash "$FLASH" --headless --serial "$SERIAL" --sim "${SIMBA_SIM:-none}" --gsm-off "$@"
