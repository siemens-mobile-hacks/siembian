#!/usr/bin/env python3
"""Build Symbian components for ARMV5 with GCCE as Raptor (sbsv2) does it.

The steps follow sbsv2/raptor: the metadata is preprocessed like raptor_meta.py does it, the compiler and linker
options come from lib/config/gcce.xml and arm.xml, the link and post-link recipes from lib/flm/e32abiv2*.flm and
e32postlink.mk. Only the urel variant of ARMV5 is built.

	mmpbuild.py prepare                      the product configuration (tools_utils_cedar) and the compiler
	                                         runtime the GCCE build links with (compsupp/rt_3_1.zip)
	mmpbuild.py export [--to DIR] BLD.INF... PRJ_EXPORTS
	mmpbuild.py extension BLD.INF...         PRJ_EXTENSIONS and gnumakefile MAKMAKE
	mmpbuild.py build [-I DIR]... MMP...     compile the resources and the sources, link and post-link
	mmpbuild.py stub MMP...                  empty DLLs with the exports of import libraries, for rombuild
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
EPOC32 = os.path.join(BUILD, "epoc32")
INCLUDE = os.path.join(EPOC32, "include")
RELEASE = os.path.join(EPOC32, "release", "armv5", "urel")
LIBDIR = os.path.join(EPOC32, "release", "armv5", "lib")
DATA = os.path.join(EPOC32, "data")
DONOR_STUBS = os.path.join(BUILD, "donor-stubs")
ELF2E32 = os.path.join(BUILD, "hosttools", "elf2e32")
RCOMP = os.path.join(BUILD, "hosttools", "rcomp")
SYMBIAN_LD = os.path.join(BUILD, "binutils-install", "bin", "arm-none-symbianelf-ld")
CEDARUTILS = os.path.join(ROOT, "symbian", "oss.FCL.sf.os.deviceplatformrelease", "symbianosbld", "cedarutils")
KERNELHWSRV = os.path.join(ROOT, "symbian", "oss.FCL.sf.os.kernelhwsrv")
VARIANT_HRH = os.path.join(INCLUDE, "variant", "Symbian_OS.hrh")

# arm.xml PLATMACROS with gcce.xml PLATMACROS.TOOLCHAIN; raptor_meta.py adds SBSV2
PLATMACROS = ["SBSV2", "GCCE", "EPOC32", "MARM", "EABI", "GENERIC_MARM", "MARM_ARMV5"]

# gcce.xml COMPILER_INTERWORK_DEFINES, then arm.xml CDEFS with ARMMACROS, gcce.xml appends __GCCE__
CDEFS = ["__MARM_INTERWORK__", "__SUPPORT_CPP_EXCEPTIONS__", "_UNICODE", "__SYMBIAN32__", "__EPOC32__", "__MARM__",
	"__EABI__", "__MARM_ARMV5__", "__GCCE__"]

# gcce.xml: CC.ARMV5, AAPCS_OPTION, CC_WARNINGS_CONTROL_OPTION, REL_OPTIMISATION, COMPILER_FPU_OPTION soft.
# There is no -fvisibility: arm-none-symbianelf-gcc hid all symbols but the EXPORT_C ones yet kept class data
# (vtables, typeinfo) visible, which arm-none-eabi-gcc cannot do; the frozen .def files decide the exports.
# arm-none-symbianelf-gcc kept the Symbian ABI of RVCT (rvct.xml --enum_is_int, 2-byte wchar_t for TText);
# arm-none-eabi-gcc defaults to the bare-metal AAPCS variant, so the two options restore it.
# GCC 6 and later drop the stores to an object before a placement new that constructs it again, which
# GCC 4.4 of the release kept and Symbian relies on (new(this) RBuf8(...) after setting iEPtrType).
CC_FLAGS = ["-march=armv5t", "-mapcs", "-mthumb-interwork", "-Wall", "-Wno-unknown-pragmas", "-O2",
	"-mfloat-abi=soft", "-pipe", "-fshort-wchar", "-fno-short-enums", "-fno-lifetime-dse"]
# The C++ dialect is the default one of the GCCE compiler of the release, GCC 4.4
CPP_LANG = ["-x", "c++", "-std=gnu++98", "-Wno-ctor-dtor-privacy"]
C_LANG = ["-x", "c"]

# gcce.xml LINKER_DEFAULT_LIBS, from the GCC multilib of the compile options, each preceded by the objects that
# tools/build-gcc-runtime.sh builds for the Symbian ABI
GCC_RUNTIME = os.path.join(BUILD, "gcc-runtime")
GCC_LIBS = []
for library in ("libsupc++", "libgcc"):
	GCC_LIBS.append(os.path.join(GCC_RUNTIME, library + "_symbian.a"))
	GCC_LIBS.append(subprocess.run(["arm-none-eabi-gcc"] + CC_FLAGS + ["-marm", f"-print-file-name={library}.a"],
		capture_output=True, text=True, check=True).stdout.strip())

# Kernel-side binaries also link the C functions libsupc++ needs, which RVCT took from its own libraries
KERNEL_GCCE_RUNTIME = "ksrt_gcce.lib"

# User-side binaries import operator new and delete (arm.xml DEFAULT_SYMBIAN_NEWLIB, standard.xml
# HAS_DEDICATED_OP_NEWDEL_LIB) and the runtime DLLs of variants.xml RUNTIME_LIBS_LIST. dfpaeabi.dso is left out:
# libgcc builds the soft-float functions hidden, so no GCCE dfpaeabi.dll can export them and every binary keeps
# them static.
USER_NEWLIB = "scppnwdl"
USER_RUNTIME_LIBS = ["drtaeabi"]

# e32abiv2*.flm: per target type the post-link type, the entry point library, the stub library
# (LINKER_STUB_LIBRARY), the static runtime, the defines
TARGET_TYPES = {
	"exe": dict(postlink="EXE", firstlib="eexe.lib", runtime="usrt3_1.lib", defines=["__EXE__"]),
	"exexp": dict(postlink="EXEXP", firstlib="eexe.lib", runtime="usrt3_1.lib", defines=["__EXE__"], exports=True),
	"dll": dict(postlink="DLL", firstlib="edll.lib", stub="edllstub.lib", runtime="usrt3_1.lib", defines=["__DLL__"],
		exports=True),
	"plugin": dict(postlink="PLUGIN", firstlib="edll.lib", stub="edllstub.lib", runtime="usrt3_1.lib",
		defines=["__DLL__"], sysdef="_Z24ImplementationGroupProxyRi,1;", uid2=0x10009d8d, exports="deffile"),
	"var": dict(postlink="VAR", firstlib="evar.lib", runtime="ksrt3_1.lib", kernel=True, exports=True,
		defines=["__DLL__"], sysdef="_Z17VariantInitialisev,1;"),
	"kext": dict(postlink="KEXT", firstlib="eext.lib", runtime="ksrt3_1.lib", kernel=True, exports=True,
		defines=["__DLL__"]),
	"kdll": dict(postlink="DLL", firstlib="ekll.lib", runtime="ksrt3_1.lib", kernel=True, exports=True,
		defines=["__DLL__"]),
	"ldd": dict(postlink="LDD", firstlib="edev.lib", runtime="ksrt3_1.lib", kernel=True,
		defines=["__DLL__"], sysdef="_Z19CreateLogicalDevicev,1;", uid2=0x100000af, exports="deffile"),
	"pdd": dict(postlink="PDD", firstlib="edev.lib", runtime="ksrt3_1.lib", kernel=True,
		defines=["__DLL__"], sysdef="_Z20CreatePhysicalDevicev,1;", uid2=0x100039d0, exports="deffile"),
	"fsy": dict(postlink="FSY", firstlib="edll.lib", stub="edllstub.lib", runtime="usrt3_1.lib", defines=["__DLL__"],
		sysdef="CreateFileSystem,1;", uid2=0x100039df, exports="deffile"),
	"implib": dict(),
	"lib": dict(),
	"klib": dict(kernel=True),
}

# e32abiv2var.flm and friends add these to SYSTEMINCLUDE for kernel-side binaries
KERNEL_SYSTEMINCLUDE = ["nkern", "kernel/arm", "memmodel/epoc", "kernel", "nkern/arm"]


def run(command, **kwargs):
	result = subprocess.run(command, **kwargs)
	if result.returncode != 0:
		sys.exit(f"failed: {' '.join(command)}")


def compile_all(mmp, kind, objdir, keep_going):
	"""Compile every source of the .mmp; with keep_going report every failing source before stopping."""
	objects = []
	failed = []
	for source in mmp.sources:
		try:
			objects.append(compile_source(mmp, kind, source, objdir))
		except SystemExit:
			if not keep_going:
				raise
			failed.append(source)
	if failed:
		sys.exit("failed sources:\n" + "\n".join(failed))
	return objects


def preprocess(path, include_dirs):
	"""Preprocess a bld.inf or .mmp file as raptor_meta.py does; return (file, line) tuples."""
	command = ["cpp", "-undef", "-nostdinc", "-x", "c", "-include", VARIANT_HRH, "-D__GNUC__=3",
		"-I", os.path.dirname(path)]
	for directory in include_dirs + [INCLUDE, os.path.join(INCLUDE, "variant")]:
		command += ["-I", directory]
	command += [f"-D{macro}=_____{macro}" for macro in PLATMACROS]
	command.append(path)
	output = subprocess.run(command, capture_output=True, text=True)
	if output.returncode != 0:
		sys.exit(f"cpp failed for {path}:\n{output.stderr}")

	protected = re.compile(r"([\\/ ]|) ?_____(" + "|".join(PLATMACROS) + r")")
	current = path
	lines = []
	for line in output.stdout.splitlines():
		marker = re.match(r'#\s*\d+\s+"([^"]+)"', line)
		if marker:
			current = marker.group(1)
			continue
		line = protected.sub(r"\1\2", line).strip()
		if line:
			lines.append((current, line))
	return lines


def find_case_insensitive(path):
	"""The metadata was written for Windows: find a file whose name differs only in case."""
	if os.path.exists(path):
		return path
	directory = find_case_insensitive(os.path.dirname(path))
	name = os.path.basename(path).lower()
	for entry in os.listdir(directory):
		if entry.lower() == name:
			return os.path.join(directory, entry)
	sys.exit(f"missing {path}")


def epoc_path(path, epocroot=BUILD):
	"""Map an /epoc32/... path of the metadata into the build tree."""
	return os.path.join(epocroot, path.replace("\\", "/").lstrip("/"))


def cmd_prepare(_args):
	"""Install the product configuration (tools_utils_cedar.mrp) and the compiler runtime (compsupp/bld.inf)."""
	os.makedirs(os.path.join(INCLUDE, "variant"), exist_ok=True)
	limit = os.environ.get("F32_MAX_SYSTEM_NAME")
	if limit is not None and (not re.fullmatch("[0-9]{1,3}", limit) or not 1 <= int(limit) <= 253):
		raise SystemExit("F32_MAX_SYSTEM_NAME must be between 1 and 253")
	shutil.copy(os.path.join(CEDARUTILS, "inc", "Symbian_OS_tb101sf.hrh"), VARIANT_HRH)
	if limit is not None:
		with open(VARIANT_HRH, "a") as product:
			product.write(f"\n#define F32_MAX_SYSTEM_NAME {int(limit)}\n")
	shutil.copy(os.path.join(CEDARUTILS, "platform_paths.hrh"), os.path.join(INCLUDE, "variant", "platform_paths.hrh"))
	with zipfile.ZipFile(os.path.join(KERNELHWSRV, "kernel", "eka", "compsupp", "rt_3_1.zip")) as runtime:
		runtime.extractall(os.path.join(EPOC32, "release"))


def cmd_export(args):
	include = epoc_path("/epoc32/include", args.to)
	for bldinf in args.bldinf:
		bldinf = os.path.abspath(bldinf)
		section = None
		for source_file, line in preprocess(bldinf, []):
			if line.upper().startswith("PRJ_"):
				section = line.upper()
				continue
			if section != "PRJ_EXPORTS":
				continue
			base = os.path.dirname(source_file)
			words = line.split()
			if words[0].lower() == ":zip":
				with zipfile.ZipFile(os.path.join(base, words[1])) as archive:
					target = epoc_path(words[2], args.to) if len(words) > 2 else args.to
					archive.extractall(target)
				continue
			source = os.path.normpath(os.path.join(base, words[0].replace("\\", "/")))
			if len(words) == 1:
				destination = os.path.join(include, os.path.basename(source))
			elif words[1].startswith(("/", "\\")):
				destination = epoc_path(words[1], args.to)
			else:
				destination = os.path.join(include, words[1].replace("\\", "/"))
			if destination.endswith("/"):
				destination = os.path.join(destination, os.path.basename(source))
			os.makedirs(os.path.dirname(destination), exist_ok=True)
			shutil.copy(find_case_insensitive(source), destination)


def run_genexec(options):
	"""kernel/eka/extension/genexec.mk: generate the executive call headers from execs.txt."""
	source = options["EXTRA_SRC_PATH"]
	include = options["INC_PATH"]
	os.makedirs(os.path.join(include, "kernel"), exist_ok=True)
	run(["perl", os.path.join(source, "genexec.pl"), "-i", os.path.join(source, "execs.txt"),
		"-e", os.path.join(include, "exec_enum.h"), "-u", os.path.join(include, "exec_user.h"),
		"-k", os.path.join(include, "kernel", "exec_kernel.h")])


def run_config(options):
	"""kernel/eka/extension/config.mk: generate the HAL values and configuration of a variant."""
	halcfg = os.path.join(options["HALPATH"], "hal", "halcfg.pl")
	header = os.path.join(INCLUDE, "platform", "hal_data.h")
	output = epoc_path("/epoc32/build/generatedcpp/hal")
	os.makedirs(output, exist_ok=True)
	prefix = options["PREFIX"]
	run(["perl", halcfg, header, os.path.join(options["SOURCE"], "values.hda"),
		os.path.join(output, prefix + "values.cpp")])
	run(["perl", halcfg, "-x", header, os.path.join(options["SOURCE"], "config.hcf"),
		os.path.join(output, prefix + "config.cpp")])


EXTENSIONS = {"base/genexec": run_genexec, "base/config": run_config}


def cmd_extension(args):
	for bldinf in args.bldinf:
		bldinf = os.path.abspath(bldinf)
		section = None
		template = None
		options = {}
		for source_file, line in preprocess(bldinf, []):
			words = line.split()
			if words[0].upper().startswith("PRJ_"):
				section = words[0].upper()
				continue
			keyword = words[0].lower()
			if section == "PRJ_MMPFILES" and keyword == "gnumakefile":
				# gnumakefile.flm runs MAKMAKE in the makefile directory after EXPORT.
				path = os.path.join(os.path.dirname(source_file), words[1].replace("\\", "/"))
				run(["make", "-C", os.path.dirname(path), "-f", os.path.basename(path), "EPOCROOT=" + BUILD + "/", "MAKMAKE"])
				continue
			if section != "PRJ_EXTENSIONS":
				continue
			if keyword == "start":
				template = words[2]
				options = {}
			elif keyword == "option":
				value = " ".join(words[2:])
				value = value.replace("$(EPOCROOT)", BUILD + "/").replace("$(EXTENSION_ROOT)", os.path.dirname(source_file))
				options[words[1]] = os.path.normpath(value)
			elif keyword == "end":
				if template not in EXTENSIONS:
					sys.exit(f"{bldinf}: unsupported extension template {template}")
				EXTENSIONS[template](options)
				template = None


class Mmp:
	"""The keywords of an .mmp file that the ARMV5 build uses."""

	def __init__(self, path, include_dirs):
		self.path = os.path.abspath(path)
		self.target = None
		self.targettype = None
		self.sources = []
		self.userinclude = []
		self.systeminclude = []
		self.macros = []
		self.compiler_options = []
		self.linker_options = []
		self.resources = []
		self.libraries = []
		self.staticlibraries = []
		self.firstlib = None
		self.deffile = None
		self.nostrictdef = False
		self.uids = []
		self.secureid = None
		self.vendorid = None
		self.capability = "none"
		self.linkas = None
		self.epocallowdlldata = False
		self.always_build_as_arm = False
		self.noexportlibrary = False
		self.exportlibrary = None
		self.epocstacksize = None
		self.epocheapsize = None
		self.epocprocesspriority = None
		self.version = "10.0"
		self.parse(preprocess(self.path, include_dirs))

	def resolved_deffile(self):
		"""raptor_meta.py resolveDefFile for ARMV5: the .def file the exports are frozen in, or None."""
		target_stem = os.path.splitext(self.target)[0]
		if not self.deffile:
			name = target_stem
		elif self.deffile.endswith("/"):
			name = (self.deffile + target_stem).replace("~", "eabi")
		else:
			name = os.path.splitext(self.deffile)[0].replace("~", "eabi")
		if not self.nostrictdef:
			name += "u"
		name += os.path.splitext(self.deffile or "")[1] or ".def"
		if "/" not in (self.deffile or ""):
			name = "../eabi/" + name
		path = os.path.normpath(os.path.join(os.path.dirname(self.path), name))
		return path if os.path.exists(path) else None

	def parse(self, lines):
		sourcepath = os.path.dirname(self.path)
		block = None
		for source_file, line in lines:
			words = line.split()
			keyword = words[0].lower()
			values = words[1:]
			base = os.path.dirname(source_file)
			resolve = lambda value: os.path.normpath(os.path.join(base, value.replace("\\", "/")))
			if block:
				if keyword == "end":
					block = None
				elif block == "resource" and keyword in ("target", "targetpath", "header"):
					self.resources[-1][keyword] = values[0] if values else None
				elif block == "resource":
					print(f"{os.path.basename(self.path)}: ignoring {line} of a resource")
				continue
			if keyword == "start":
				block = values[0].lower()
				if block == "resource":
					source = os.path.join(sourcepath, values[1].replace("\\", "/"))
					self.resources.append({"source": os.path.normpath(source)})
				else:
					print(f"{os.path.basename(self.path)}: skipping START {values[0]} block")
				continue
			if keyword == "target":
				self.target = values[0]
			elif keyword == "targettype":
				self.targettype = values[0].lower()
			elif keyword == "sourcepath":
				sourcepath = epoc_path(values[0]) if values[0].startswith(("/", "\\")) else resolve(values[0])
			elif keyword == "source":
				self.sources += [os.path.join(sourcepath, value) for value in values]
			elif keyword == "userinclude":
				self.userinclude += [epoc_path(value) if value.startswith(("/", "\\")) else resolve(value)
					for value in values]
			elif keyword == "systeminclude":
				self.systeminclude += [epoc_path(value) if value.startswith(("/", "\\")) else resolve(value)
					for value in values]
			elif keyword == "macro":
				self.macros += values
			elif keyword == "option" and values[0].lower() == "gcce":
				self.compiler_options += values[1:]
			elif keyword == "linkeroption" and values[0].lower() == "gcce":
				self.linker_options += values[1:]
			elif keyword == "library":
				self.libraries += values
			elif keyword == "staticlibrary":
				self.staticlibraries += values
			elif keyword == "firstlib":
				self.firstlib = values[0]
			elif keyword == "deffile":
				self.deffile = values[0].replace("\\", "/")
			elif keyword == "nostrictdef":
				self.nostrictdef = True
			elif keyword == "uid":
				self.uids = values
			elif keyword == "secureid":
				self.secureid = values[0]
			elif keyword == "vendorid":
				self.vendorid = values[0]
			elif keyword == "capability":
				self.capability = "+".join(values)
			elif keyword == "linkas":
				self.linkas = values[0]
			elif keyword == "epocallowdlldata":
				self.epocallowdlldata = True
			elif keyword == "always_build_as_arm":
				self.always_build_as_arm = True
			elif keyword == "exportlibrary":
				self.exportlibrary = values[0]
			elif keyword == "noexportlibrary":
				self.noexportlibrary = True
			elif keyword == "epocstacksize":
				self.epocstacksize = values[0]
			elif keyword == "epocheapsize":
				self.epocheapsize = values
			elif keyword == "epocprocesspriority":
				self.epocprocesspriority = values[0]
			elif keyword == "version":
				self.version = values[0]
			else:
				print(f"{os.path.basename(self.path)}: ignoring {keyword}")


def compile_source(mmp, kind, source, objdir):
	kernel = kind.get("kernel", False)
	arm = mmp.always_build_as_arm or kernel
	defines = CDEFS + mmp.macros + kind.get("defines", [])
	if kernel:
		defines.append("__KERNEL_MODE__")
	cia = source.lower().endswith(".cia")
	if cia:
		defines.append("__CIA__")
	command = ["arm-none-eabi-g++"] + CC_FLAGS
	command += ["-fno-exceptions"] if kernel else ["-fexceptions"]
	command += ["-marm"] if arm or cia else ["-mthumb", "-D__MARM_THUMB__"]
	command += [f"-D{define}" for define in defines]
	command += [f'-D__PRODUCT_INCLUDE__="{VARIANT_HRH}"']
	command += ["-include", os.path.join(ROOT, "toolchain", "gcce_prefix.h")]
	command += ["-include", os.path.join(INCLUDE, "gcce", "gcce.h")]
	for directory in mmp.userinclude:
		command += ["-I", directory]
	systeminclude = list(mmp.systeminclude)
	if kernel:
		systeminclude += [os.path.join(INCLUDE, directory) for directory in KERNEL_SYSTEMINCLUDE]
	for directory in systeminclude + [os.path.join(INCLUDE, "variant")]:
		command += ["-I", directory]
	command += mmp.compiler_options
	command += (C_LANG if source.lower().endswith(".c") else CPP_LANG)
	obj = os.path.join(objdir, os.path.basename(source) + ".o")
	run(command + ["-c", source, "-o", obj])
	return obj


def build_resource(mmp, resource, objdir):
	"""resource.mk: preprocess a resource file of the SC language and compile it, with its header if one is asked for."""
	source = find_case_insensitive(resource["source"])
	name = os.path.splitext(resource.get("target") or os.path.basename(source))[0].lower()
	preprocessed = os.path.join(objdir, name + ".rpp")
	command = ["cpp", "-undef", "-nostdinc", "-x", "c", "-D_UNICODE", "-DLANGUAGE_SC", "-DLANGUAGE_sc",
		"-include", VARIANT_HRH]
	command += [f"-D{macro}" for macro in mmp.macros]
	for directory in [os.path.dirname(source)] + mmp.userinclude + mmp.systeminclude:
		command += ["-I", directory]
	run(command + [source, "-o", preprocessed])

	# raptor_meta.py getDefaultResourceTargetPath
	target_path = resource.get("targetpath", "resource/plugins" if mmp.targettype == "plugin" else "")
	target_path = target_path.replace("\\", "/").strip("/").lower()
	output = os.path.join(DATA, "z" if target_path else "", target_path, name + ".rsc")
	os.makedirs(os.path.dirname(output), exist_ok=True)
	compile_command = [RCOMP, "-m045,046,047", "-u", f"-o{output}", f"-s{preprocessed}"]
	if "header" in resource:
		compile_command.append(f"-h{os.path.join(INCLUDE, name + '.rsg')}")
	if os.path.exists(output):
		os.remove(output)
	run(compile_command, env=os.environ | {"PATH": os.path.dirname(RCOMP) + os.pathsep + os.environ["PATH"]})
	if not os.path.exists(output):	# rcomp returns 0 when uidcrc fails
		sys.exit(f"rcomp did not write {output}")
	print(f"built {output}")


def load_mmp(path, args):
	mmp = Mmp(path, args.include)
	mmp.libraries = args.library + mmp.libraries
	mmp.systeminclude += [os.path.abspath(directory) for directory in args.headers]
	return mmp


def cmd_build(args):
	if not args.standalone:
		for path in args.mmp:
			build_mmp(load_mmp(path, args), args.keep_going)
		return

	from audio_build import audio_build_directory
	with audio_build_directory() as output:
		for path in args.mmp:
			build_mmp(load_mmp(path, args), args.keep_going, output)


def cmd_stub(args):
	"""rombuild links an image only to DLLs of its own ROM: these stand in for the donor DLLs until romlink.py."""
	release = os.path.join(DONOR_STUBS, "urel")
	os.makedirs(release, exist_ok=True)
	for path in args.mmp:
		mmp = Mmp(path, [])
		stem, extension = os.path.splitext(mmp.linkas)
		objdir = os.path.join(DONOR_STUBS, "obj", stem)
		os.makedirs(objdir, exist_ok=True)
		deffile = fill_ordinal_gaps(mmp.resolved_deffile(), objdir)
		base = os.path.join(objdir, stem)
		with open(deffile) as exports, open(base + ".s", "w") as source:
			source.write(".text\n.arm\n.hidden _E32Dll\n.global _E32Dll\n_E32Dll: bx lr\n")
			for name in re.findall(r"^\s*(\S+)\s+@\s*\d+\s+NONAME\s*(?:;.*)?$", exports.read(), re.MULTILINE):
				source.write(f".global {name}\n.type {name}, %function\n{name}: .word 0\n")
			if mmp.epocallowdlldata:
				source.write(".data\n.word 1\n")
		image = f"{stem}{{000a0000}}{extension}"
		run(["arm-none-eabi-as", "-march=armv5t", "-mthumb-interwork", base + ".s", "-o", base + ".o"])
		run([SYMBIAN_LD, "-shared", "-Ttext", "0x8000", "-Tdata", "0x400000", "--default-symver", "-soname", image,
			"--entry", "_E32Dll", base + ".o", "-o", base + ".sym"])
		run([ELF2E32, "--sid=0", f"--version={mmp.version}", "--capability=all", f"--linkas={image}", "--fpu=softvfp",
			"--targettype=DLL", f"--output={os.path.join(release, mmp.linkas)}", f"--elfinput={base}.sym",
			"--uid1=0x10000079", "--uid2=0x1000008d", "--uid3=0", "--compressionmethod=inflate", f"--libpath={LIBDIR}",
			"--dlldata", f"--definput={deffile}", f"--defoutput={base}.def", f"--dso={base}.dso"])


def target_kind(mmp):
	"""The settings of the target type; e32abiv2exexp.flm makes an exexp with the kc_exe first library kernel-side."""
	kind = dict(TARGET_TYPES[mmp.targettype])
	if mmp.targettype == "exexp" and mmp.firstlib and "kc_exe" in mmp.firstlib.lower():
		kind.update(kernel=True, runtime="ksrt3_1.lib")
	return kind


def fill_ordinal_gaps(deffile, objdir):
	"""elf2e32 takes only consecutive ordinals, but the .def file of a foreign DLL may name just the exports in use."""
	with open(deffile) as source:
		exports = {int(match[1]): line for line in source if (match := re.match(r"\s*[^\s;]\S*\s+@\s*(\d+)\b", line))}
	last = max(exports, default=0)
	if len(exports) == last:
		return deffile
	path = os.path.join(objdir, os.path.basename(deffile))
	with open(path, "w") as target:
		target.write("EXPORTS\n")
		for ordinal in range(1, last + 1):
			target.write(exports.get(ordinal, f"\tUnused{ordinal} @ {ordinal} NONAME ABSENT\n"))
	return path


def build_mmp(mmp, keep_going, output=None):
	standalone = output is not None
	stem = os.path.splitext(mmp.target)[0]
	if standalone and mmp.targettype in ("implib", "lib", "klib"):
		sys.exit("standalone builds require an executable image")
	if standalone:
		mmp.userinclude.insert(0, os.path.join(output, "include"))
	release = os.path.join(output, "urel") if standalone else RELEASE
	objdir = os.path.join(output or BUILD, "obj", mmp.target)
	os.makedirs(objdir, exist_ok=True)
	modules = [s for s in mmp.sources if s.endswith(".teak.asm")]
	if modules:
		from teak_module import assemble_modules
		assemble_modules(modules, objdir)
		mmp.userinclude.insert(0, objdir)
		mmp.sources = [s for s in mmp.sources if s not in modules]
	for resource in mmp.resources:
		build_resource(mmp, resource, objdir)
	if mmp.targettype == "none":
		return
	kind = target_kind(mmp)
	objects = compile_all(mmp, kind, objdir, keep_going)

	# e32abiv2implib.flm: an import library fronts a DLL (REQUESTEDTARGETEXT dll) unless LINKAS names one
	link_as = mmp.linkas or (stem + ".dll" if mmp.targettype == "implib" else mmp.target)
	link_as_stem, link_as_ext = os.path.splitext(link_as)
	link_as_versioned = f"{link_as_stem}{{000a0000}}{link_as_ext}"
	import_library = (mmp.exportlibrary or stem).lower()
	if not standalone:
		os.makedirs(LIBDIR, exist_ok=True)

	if mmp.targettype == "implib":
		# e32importlib.mk importlibtargetversioned_arm: the import library straight from the frozen .def file
		deffile = mmp.resolved_deffile()
		if not deffile:
			sys.exit(f"{mmp.path}: the .def file of the import library is missing")
		deffile = fill_ordinal_gaps(deffile, objdir)
		uids = [int(uid, 0) for uid in mmp.uids]
		dso = os.path.join(LIBDIR, import_library + "{000a0000}.dso")
		run([ELF2E32, f"--sid=0x{uids[1] if len(uids) > 1 else 0:08x}", f"--version={mmp.version}",
			f"--definput={deffile}", f"--dso={dso}", f"--linkas={link_as_versioned}"])
		shutil.copy(dso, os.path.join(LIBDIR, import_library + ".dso"))
		print(f"built {dso}")
		return

	if mmp.targettype in ("lib", "klib"):
		os.makedirs(RELEASE, exist_ok=True)
		library = os.path.join(RELEASE, mmp.target)
		if os.path.exists(library):
			os.remove(library)
		run(["arm-none-eabi-ar", "cr", library] + objects)
		print(f"built {library}")
		return

	elf = os.path.join(objdir, mmp.target + ".sym")
	firstlib = mmp.firstlib or kind["firstlib"]
	entry = "_E32Startup" if kind["postlink"] in ("EXE", "EXEXP") else "_E32Dll"
	# e32abiv2.flm linkandpostlink with gcce.xml options, run by the BPABI linker of the GCCE toolchain
	# libgcc and libsupc++ come in the bare-metal AAPCS variant; no enum or wchar_t object crosses their
	# interfaces, so their build attributes may differ from the Symbian ones
	command = [SYMBIAN_LD, "-shared", "--no-undefined", "--no-enum-size-warning", "--no-wchar-size-warning",
		"-Ttext", "0x8000", "-Tdata", "0x400000",
		"--default-symver", "-soname", link_as_versioned, "--entry", entry, "-u", entry, os.path.join(RELEASE, firstlib),
		"-o", elf, "-Map", elf + ".map"]
	command += mmp.linker_options
	command += objects
	if "stub" in kind:
		command.append(os.path.join(RELEASE, kind["stub"]))
	command += [os.path.join(RELEASE, library) for library in mmp.staticlibraries]
	runtime = [os.path.join(RELEASE, kind["runtime"])]
	if kind.get("kernel"):
		runtime.append(os.path.join(RELEASE, KERNEL_GCCE_RUNTIME))
	imports = [os.path.splitext(library)[0].lower() for library in mmp.libraries]
	if not kind.get("kernel"):
		# e32abiv2.flm: a runtime DLL does not link its own import library, nor the new and delete library
		if stem not in USER_RUNTIME_LIBS and stem != USER_NEWLIB:
			imports.append(USER_NEWLIB)
		imports += [library for library in USER_RUNTIME_LIBS if library != stem]
	command += [os.path.join(LIBDIR, library + "{000a0000}.dso") for library in imports]
	command += ["--start-group"] + runtime + GCC_LIBS + ["--end-group"]
	run(command)

	os.makedirs(release, exist_ok=True)
	uids = [int(uid, 0) for uid in mmp.uids]
	uid1 = 0x1000007A if kind["postlink"] in ("EXE", "EXEXP") else 0x10000079
	uid3 = uids[1] if len(uids) > 1 else 0
	postlink = [ELF2E32, f"--sid=0x{int(mmp.secureid, 0) if mmp.secureid else uid3:08x}",
		f"--version={mmp.version}", f"--capability={mmp.capability}", f"--linkas={link_as_versioned}", "--fpu=softvfp",
		f"--targettype={kind['postlink']}", f"--output={os.path.join(release, mmp.target)}", f"--elfinput={elf}",
		f"--uid1=0x{uid1:08x}", f"--uid2=0x{kind.get('uid2', uids[0] if uids else 0):08x}", f"--uid3=0x{uid3:08x}",
		"--compressionmethod=inflate", f"--libpath={LIBDIR}"]
	if mmp.vendorid:
		postlink.append(f"--vid=0x{int(mmp.vendorid, 0):08x}")
	if mmp.epocallowdlldata or kind["postlink"] == "EXEXP":	# e32abiv2exexp.flm sets EPOCALLOWDLLDATA
		postlink.append("--dlldata")
	if mmp.epocstacksize:
		postlink.append(f"--stack={mmp.epocstacksize}")
	if mmp.epocheapsize:
		postlink.append(f"--heap={mmp.epocheapsize[0]},{mmp.epocheapsize[1]}")
	if mmp.epocprocesspriority:
		postlink.append(f"--priority={mmp.epocprocesspriority}")
	if "sysdef" in kind:
		postlink.append(f"--sysdef={kind['sysdef']}")
	# e32abiv2ldd.flm and the other fixed export types: frozen exports only with an explicit DEFFILE, but
	# e32postlink.mk passes --defoutput and --dso whenever the target type CANHAVEEXPORTS
	can_have_exports = "exports" in kind
	exports = kind.get("exports") == "deffile" and mmp.deffile or kind.get("exports") is True
	if exports:
		deffile = mmp.resolved_deffile()
		if deffile:
			postlink.append(f"--definput={deffile}")
	if can_have_exports:
		# without an import library the generated one stays in the intermediate directory
		dso_dir = LIBDIR if exports and not mmp.noexportlibrary and not standalone else objdir
		postlink += [f"--defoutput={os.path.join(objdir, stem + '.def')}",
			f"--dso={os.path.join(dso_dir, import_library + '{000a0000}.dso')}"]
	run(postlink)
	if exports and not mmp.noexportlibrary and not standalone:
		dso = os.path.join(LIBDIR, import_library + "{000a0000}.dso")
		shutil.copy(dso, os.path.join(LIBDIR, import_library + ".dso"))
	print(f"built {os.path.join(release, mmp.target)}")


def main():
	parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	commands = parser.add_subparsers(dest="command", required=True)
	commands.add_parser("prepare").set_defaults(handler=cmd_prepare)
	export = commands.add_parser("export")
	export.add_argument("--to", default=BUILD, help="directory that holds the epoc32 tree (default build)")
	export.add_argument("bldinf", nargs="+")
	export.set_defaults(handler=cmd_export)
	extension = commands.add_parser("extension")
	extension.add_argument("bldinf", nargs="+")
	extension.set_defaults(handler=cmd_extension)
	stub = commands.add_parser("stub", help="build empty DLLs with the exports of import libraries, for rombuild")
	stub.add_argument("mmp", nargs="+")
	stub.set_defaults(handler=cmd_stub)
	build = commands.add_parser("build")
	build.add_argument("--standalone", action="store_true", help="link images in SIMBA_AUDIO_TEST_DIR (default build/audio) against the main build libraries")
	build.add_argument("-I", dest="include", action="append", default=[], help="include directory for the metadata")
	build.add_argument("--headers", action="append", default=[],
		help="directory of headers that are not exported to the build tree, searched after those of the .mmp")
	build.add_argument("--library", action="append", default=[], help="import library to link before those of the .mmp")
	build.add_argument("-k", "--keep-going", action="store_true", help="compile every source before stopping")
	build.add_argument("mmp", nargs="+")
	build.set_defaults(handler=cmd_build)
	args = parser.parse_args()
	args.handler(args)


if __name__ == "__main__":
	main()
