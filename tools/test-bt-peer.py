import argparse
import socket
import struct
from usbip import UsbDevice


def command(device, opcode, data=b""):
	packet = struct.pack("<HB", opcode, len(data)) + data
	device.transfer(0, packet, struct.pack("<BBHHH", 32, 0, 0, 0, len(packet)))


def event(device):
	data = device.transfer(0x81, 64)
	if len(data) < 2:
		raise RuntimeError("Missing HCI event header")
	while len(data) < 2 + data[1]:
		data += device.transfer(0x81, 64)
	return data


def read_acl(device):
	packet = device.transfer(0x82, 64)
	if len(packet) < 4:
		raise RuntimeError("Missing ACL header")
	length = 4 + int.from_bytes(packet[2:4], "little")
	while len(packet) < length:
		packet += device.transfer(0x82, 64)
	return packet


def echo(device, handle):
	request = read_acl(device)
	if len(request) < 16 or request[6:9] != bytes.fromhex("010002"):
		raise RuntimeError(f"Expected L2CAP connection request: {request.hex()}")
	device.transfer(2, struct.pack("<HH", handle | 0x2000, 8) + bytes.fromhex("04000100082a0000"))
	reply = read_acl(device)
	if reply != struct.pack("<HH", handle | 0x2000, 8) + bytes.fromhex("04000100092a0000"):
		raise RuntimeError(f"Incorrect L2CAP echo response: {reply.hex()}")
	print("PASS L2CAP echo", flush=True)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("port", type=int)
	parser.add_argument("--echo", action="store_true", help="check L2CAP data before authentication")
	parser.add_argument("--stay", action="store_true", help="keep the peer connected after authentication")
	args = parser.parse_args()
	with socket.create_connection(("127.0.0.1", args.port), timeout=5) as sock:
		device = UsbDevice(sock, 0x1b36, 0)
		for opcode, data in [(0xc03, b""), (0xc13, b"Simba Test PC".ljust(248, b"\0")),
				(0xc24, bytes.fromhex("0c0200")), (0xc1a, b"\3")]:
			command(device, opcode, data)
			reply = event(device)
			if reply[:6] != struct.pack("<BBBHB", 14, 4, 1, opcode, 0):
				raise RuntimeError(f"HCI setup failed for {opcode:04x}")
		print("Discoverable as Simba Test PC", flush=True)
		sock.settimeout(360)
		authenticated = False
		while True:
			reply = event(device)
			code = reply[0]
			if code == 4:
				command(device, 0x0409, reply[2:8] + b"\1")
			elif code == 3:
				if reply[2]:
					raise RuntimeError(f"Connection failed with status {reply[2]}")
				print("PASS ACL connection", flush=True)
				if args.echo:
					echo(device, int.from_bytes(reply[3:5], "little"))
				command(device, 0x0411, reply[3:5])
			elif code == 0x17:
				command(device, 0x040c, reply[2:8])
			elif code == 0x16:
				command(device, 0x040d, reply[2:8] + b"\4" + b"1234".ljust(16, b"\0"))
			elif code == 6:
				if reply[2]:
					raise RuntimeError(f"Authentication failed with status {reply[2]}")
				authenticated = True
				print("PASS authentication", flush=True)
				if not args.stay:
					return
			elif code == 5:
				if authenticated:
					print("Disconnected after authentication", flush=True)
					return
				raise RuntimeError("Disconnected before authentication")


if __name__ == "__main__":
	main()
