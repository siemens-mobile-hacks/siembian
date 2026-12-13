import struct


def receive(sock, size):
	data = bytearray()
	while len(data) < size:
		chunk = sock.recv(size - len(data))
		if not chunk:
			raise EOFError("USB/IP disconnected")
		data.extend(chunk)
	return bytes(data)


class UsbDevice:
	def __init__(self, sock, vendor, product):
		self.sock = sock
		self.sequence = 0
		sock.sendall(struct.pack(">HHI32s", 0x111, 0x8003, 0, b"1-1"))
		if struct.unpack(">HHI", receive(sock, 8)) != (0x111, 3, 0):
			raise RuntimeError("USB/IP import failed")
		device = receive(sock, 312)
		if device[300:304] != struct.pack(">HH", vendor, product):
			raise RuntimeError("Unexpected USB test device")
		self.transfer(0, b"", bytes.fromhex("0009010000000000"))

	def transfer(self, endpoint, data, setup=b""):
		self.sequence += 1
		direction = endpoint >> 7
		size = data if direction else len(data)
		header = struct.pack(">10I8s", 1, self.sequence, 0x10001, direction, endpoint & 0x7f, 0, size, 0, 0, 0, setup)
		self.sock.sendall(header if direction else header + data)
		reply = struct.unpack(">12I", receive(self.sock, 48))
		if reply[:2] != (3, self.sequence) or reply[5] or reply[6] > size:
			raise RuntimeError(f"USB/IP transfer {self.sequence} failed: {reply}")
		if direction:
			if not reply[6]:
				raise RuntimeError("Unexpected empty USB packet")
			return receive(self.sock, reply[6])
		if reply[6] != size:
			raise RuntimeError("Incomplete USB write")
