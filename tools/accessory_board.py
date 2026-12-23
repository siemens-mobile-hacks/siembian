import os


def accessory_board(root, board):
	include = board.parent / "include/siemens-sg2-elka.toml"
	mixins = include.parent / "mixins"
	base = (mixins / "siemens-accessory-nano.toml").read_text()
	profiles = """accessories = {
	test-44 = { gpio = { AC_RX = 0, AC_CTS = 0, AC_RTS = 1, AC_DCD = 0 }, },
	test-cc = { gpio = { AC_RX = 1, AC_CTS = 0, AC_RTS = 1, AC_DCD = 0 }, },
	test-99 = { gpio = { AC_RX = 1, AC_CTS = 0, AC_RTS = 0, AC_DCD = 1 }, },
	test-5d = { gpio = { AC_RX = "AC_TX", AC_CTS = 0, AC_RTS = 0, AC_DCD = 0 }, },
	test-57 = { gpio = { AC_RX = 0, AC_CTS = "AC_TX", AC_RTS = 0, AC_DCD = 0 }, port = { "HEADSET_STEREO:IN" = "PMIC:STEREO", "HEADSET_MIC:OUT" = "DSP:AFE_MIC2" }, },
	test-5f = { gpio = { AC_RX = "AC_TX", AC_CTS = "AC_TX", AC_RTS = 0, AC_DCD = 0 }, port = { "HEADSET_MONO:IN" = "PMIC:STEREO", "HEADSET_MIC:OUT" = "DSP:AFE_MIC2" }, },"""
	(root / "phywas-accessory.toml").write_text(base.replace("accessories = {", profiles, 1))
	shared = include.read_text().replace("mixins/siemens-accessory-nano.toml", "phywas-accessory.toml")
	(root / "phywas-shared.toml").write_text(shared.replace("mixins/", os.path.relpath(mixins, root) + "/"))
	target = root / "phywas-board.toml"
	config = board.read_text().replace("include/" + include.name, "phywas-shared.toml")
	target.write_text(config.replace("include/mixins/", os.path.relpath(mixins, root) + "/"))
	return target


def read_prompt(control):
	response = b""
	while b"(qemu)" not in response:
		chunk = control.recv(4096)
		if not chunk:
			raise RuntimeError("Monitor closed")
		response += chunk
	if b"Error:" in response:
		raise RuntimeError(response)


def plug(control, name):
	control.sendall(f"qom-set IO_CONNECTOR accessory {name}\n".encode())
	read_prompt(control)
