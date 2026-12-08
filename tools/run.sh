#!/bin/sh
# Boot a simba fullflash in pmb887x-emu as an EL71; USART0 goes to the given file or to stdio.
set -eu
FLASH="${1:?usage: run.sh FULLFLASH [SERIAL_LOG] [EMU_ARG...]}"
SERIAL="${2:-stdio}"
[ $# -ge 2 ] && shift 2 || shift 1
EMU="${PMB887X_EMU:-$HOME/dev/sie/pmb887x-emu/build/pmb887x-emu}"
case "$SERIAL" in stdio) ;; *) SERIAL="file:$SERIAL" ;; esac
exec "$EMU" --device siemens-el71 --fullflash "$FLASH" --headless --serial "$SERIAL" --sim none --gsm-off "$@"
