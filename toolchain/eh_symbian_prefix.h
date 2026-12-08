/* Prefix for the libsupc++ sources that tools/build-gcc-runtime.sh builds for the Symbian ABI.
 * Under __symbian__ libgcc's unwind.h overrides the encoding of the typeinfo table of the C++ exception
 * tables with DW_EH_PE_absptr, but eh_personality.cc and eh_call.cc apply the override only
 * "#if _GLIBCXX_OVERRIDE_TTYPE_ENCODING", and DW_EH_PE_absptr is zero. arm-none-symbianelf-gcc wrote absptr
 * into the tables itself; arm-none-eabi-gcc writes pcrel, which does not match the absolute addresses that
 * the Symbian linker resolves R_ARM_TARGET2 to. DW_EH_PE_udata4 is the same absolute 32-bit address. */
#include <unwind.h>
#undef _GLIBCXX_OVERRIDE_TTYPE_ENCODING
#define _GLIBCXX_OVERRIDE_TTYPE_ENCODING DW_EH_PE_udata4
