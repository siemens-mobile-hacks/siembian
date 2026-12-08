/*
 * Prefix header for GCCE code built with arm-none-eabi-gcc instead of arm-none-symbianelf-gcc, included before
 * gcce/gcce.h. The Symbian target of GCC took the __declspec forms gcce.h uses; give them the same meaning.
 * Exports are decided by elf2e32 from the .def files, so dllexport only keeps the symbol visible.
 */
#define __declspec(spec) __declspec_##spec
#define __declspec_dllexport __attribute__((visibility("default")))
#define __declspec_dllimport
#define __declspec_notshared
#define __declspec_naked __attribute__((naked))
#define __declspec_noreturn __attribute__((noreturn))
