# Hybrid ROM with a donor user side

The hybrid ROM runs the user side of a Nokia S60 3rd Edition firmware (the donor) on our kernel and base services.
Tested with the Nokia N73 RM-133 v4.0839.42 package.
The donor's files never go into the repository: give the build your own copy of the firmware package.

## Build

```sh
export BOARD=siemens-el71_32m
export SIMBA_BASE_FULLFLASH=/path/to/EL71.bin
export SIMBA_DONOR=/path/to/N73_RM-133_4.0839.42.2.1_Me_AR
tools/build-kernel.sh && tools/build-user.sh && tools/build-bootstrap.sh
tools/build-hybrid.sh
tools/run.sh build/simba-hybrid-sg2-32m.bin build/hybrid/run.log
```

- `SIMBA_DONOR` is the directory with the firmware's `.fpsx` (or `.C00`) and ROFX `.V08` files.
- `tools/donor-extract.py` unpacks it once into `build/donor`: the core XIP ROM `core.rom` and the files of the ROFS and ROFX images.
- `tools/donor-obey.py` lists the ROFS and ROFX files for our ROM part, `tools/romlink.py` links our part to the donor's core ROM.
- The output is `build/simba-hybrid-<image>.bin`, a fullflash for pmb887x-emu.

## Limits

- The hybrid ROM is about 61 MB: it needs the `siemens-el71_32m` board of pmb887x-emu (32 MiB RAM, 128 MiB flash), which no real phone has.
- Media, installation packages and the languages but English stay out of the ROM.
- The donor's window server configuration is changed to one portrait screen mode in 16-bit colour.
- The boot stops at the donor's window server: the display driver for its screen driver is not done yet.
