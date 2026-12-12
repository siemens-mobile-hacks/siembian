# Siembian

Siembian ports Symbian OS (EKA2) to PMB8876 phones, starting with the BenQ-Siemens EL71.
The base port boots TextShell and can run the Nokia E50 S60 user interface in [pmb887x-emu](https://github.com/siemens-mobile-hacks/pmb887x-emu) with 16 MiB of RAM and 64 MiB of flash.
The E50 build reaches standby and Menu and plays the startup sound on DSP mask 0801.

Use the emulator for testing. Physical hardware is unverified, and the hybrid flash layout can overwrite existing user data.

## Get the sources

```sh
git clone --recurse-submodules https://github.com/siemens-mobile-hacks/siembian.git
cd siembian
```

The three SymbianSource forks under `symbian/` use `main` for development.
The superproject pins the exact commits used by the build.

## Build on Linux

Use a host compiler with 32-bit C++ support, Arm GNU Toolchain 14.2 (`arm-none-eabi`), Python 3, Perl, GNU Make, curl and xxd.
The linker and runtime scripts download the required GNU sources.

```sh
tools/build-hosttools.sh
tools/build-binutils.sh
tools/build-gcc-runtime.sh
```

Supply your own EL71 fullflash for the bootcore and EEPROM.
The Siemens port selects the PMB8876 DSP User ROM by mask version (0800 or 0801) on every supported phone.
The audio routing script is specific to the EL71.
For TextShell, run the following commands with the emulator built and `PMB887X_EMU` pointing to its launcher.

```sh
export BOARD=siemens-el71
export SIMBA_BASE_FULLFLASH=/path/to/EL71.bin
export PMB887X_EMU=/path/to/pmb887x-emu/build/pmb887x-emu
tools/build-bootstrap.sh
tools/build-kernel.sh
tools/build-user.sh
tools/build-rom.sh
tools/run.sh build/simba-sg2-16m.bin
```

For S60, follow the [hybrid ROM guide](doc/hybrid.md) with your own Nokia E50 or N73 firmware package.
The guide covers the donor versions, memory layouts, emulator tests and current limitations.
