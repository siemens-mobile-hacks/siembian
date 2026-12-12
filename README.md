# Siembian

Symbian OS for PMB8876 phones.

## Build on Linux

Requires g++ with 32-bit support, Arm GNU Toolchain 14.2 (`arm-none-eabi`), Python 3, Perl, GNU Make, curl and xxd.

```sh
git clone --recurse-submodules https://github.com/siemens-mobile-hacks/siembian.git
cd siembian

tools/build-hosttools.sh
tools/build-binutils.sh
tools/build-gcc-runtime.sh

export BOARD=siemens-el71
export SIMBA_BASE_FULLFLASH=/path/to/EL71.bin

tools/build-bootstrap.sh
tools/build-kernel.sh
tools/build-user.sh
tools/build-rom.sh
```

TextShell output is `build/simba-sg2-16m.bin`.

### Nokia E50 (RM-170)

Requires `liblz4.so.1` and the firmware files `RM170p_0736.C01` and `RM170p_0736.L14`.

```sh
export SIMBA_DONOR=/path/to/RM-170
tools/build-hybrid.sh --rm170
```

### Nokia N73 (RM-133, 32 MiB emulator)

```sh
export BOARD=siemens-el71_32m
export SIMBA_DONOR=/path/to/RM-133
tools/build-bootstrap.sh
tools/build-hybrid.sh
```
