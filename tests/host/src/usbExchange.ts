import { UsbDevice, UsbStallError } from "./UsbDevice.ts";

const TYPE_STANDARD_IN = 0x80;
const TYPE_STANDARD_OUT = 0x00;
const TYPE_STANDARD_ENDPOINT_OUT = 0x02;
const TYPE_VENDOR_INTERFACE_IN = 0xC1;
const TYPE_VENDOR_INTERFACE_OUT = 0x41;
const CLEAR_FEATURE = 1;
const SET_FEATURE = 3;
const GET_DESCRIPTOR = 6;
const SET_CONFIGURATION = 9;
/* The vendor requests of tests/ll/usb/t_usb.cpp. */
const STORE = 1;
const LOAD = 2;
const CANCEL = 3;
const RECONNECT = 4;
const CONFIGURATION = 1;
const DESCRIPTOR_CONFIGURATION = 2;
const DESCRIPTOR_ENDPOINT = 5;
const FEATURE_ENDPOINT_HALT = 0;
const ENDPOINT_IN = 0x80;
const MAX_DESCRIPTOR = 255;
const UNKNOWN_REQUEST = 0x7F;
const CONTROL_BUFFER = 256;
/* One packet is 64 bytes and one buffer of the USB channel is 4096 bytes. */
const CONTROL_SIZES = [0, 1, 63, 64, 65, 128, 256];
const BULK_SIZES = [1, 63, 64, 65, 512, 513, 4095, 4096, 4097, 19999];

interface Endpoints {
	input: number;
	output: number;
}

/** Talks to the echo interface of t_usb. Throws at the first difference. */
export async function checkUsbExchange(port: number, unplug: () => Promise<void>) {
	let device: UsbDevice | undefined;
	try {
		device = await UsbDevice.connect(port);
		const endpoints = await configure(device);
		await checkControl(device);
		await checkBulk(device, endpoints);
		await checkStall(device, endpoints);
		/* The cancelled data must not reach the host. */
		await device.controlOut({ type: TYPE_VENDOR_INTERFACE_OUT, request: CANCEL });
		await checkEcho(device, endpoints, 100);

		await device.controlOut({ type: TYPE_VENDOR_INTERFACE_OUT, request: RECONNECT });
		device.close();
		device = await UsbDevice.connect(port);
		await checkEcho(device, await configure(device), 100);
	} finally {
		/* The emulator resets the bus when the connection closes, so the cable goes first. */
		await unplug();
		device?.close();
	}
}

async function configure(device: UsbDevice): Promise<Endpoints> {
	const setup = {
		type: TYPE_STANDARD_IN,
		request: GET_DESCRIPTOR,
		value: DESCRIPTOR_CONFIGURATION << 8,
	};
	const descriptors = await device.controlIn(setup, MAX_DESCRIPTOR);
	const addresses: number[] = [];
	for (let i = 0; i < descriptors.length; i += descriptors[i]!) {
		if (descriptors[i] == 0)
			throw new Error("the configuration has an empty descriptor");
		if (descriptors[i + 1] == DESCRIPTOR_ENDPOINT)
			addresses.push(descriptors[i + 2]!);
	}
	const input = addresses.find(address => address & ENDPOINT_IN);
	const output = addresses.find(address => !(address & ENDPOINT_IN));
	if (!input || !output)
		throw new Error(`the interface needs an endpoint in each direction, it has ${addresses.join(", ")}`);
	await device.controlOut({
		type: TYPE_STANDARD_OUT,
		request: SET_CONFIGURATION,
		value: CONFIGURATION,
	});
	return { input: input & ~ENDPOINT_IN, output };
}

async function checkControl(device: UsbDevice) {
	for (const size of CONTROL_SIZES) {
		const data = createPattern(size);
		await device.controlOut({ type: TYPE_VENDOR_INTERFACE_OUT, request: STORE }, data);
		const stored = await device.controlIn({
			type: TYPE_VENDOR_INTERFACE_IN,
			request: LOAD,
		}, CONTROL_BUFFER);
		compare(stored, data, "control");
	}
}

async function checkBulk(device: UsbDevice, endpoints: Endpoints) {
	for (const size of BULK_SIZES)
		await checkEcho(device, endpoints, size);
}

async function checkStall(device: UsbDevice, endpoints: Endpoints) {
	await expectStall(device.controlIn({ type: TYPE_STANDARD_IN, request: UNKNOWN_REQUEST }, 1), "an unknown request");
	await checkControl(device);

	const halt = {
		type: TYPE_STANDARD_ENDPOINT_OUT,
		value: FEATURE_ENDPOINT_HALT,
		index: endpoints.input | ENDPOINT_IN,
	};
	await device.controlOut({ ...halt, request: SET_FEATURE });
	await expectStall(device.read(endpoints.input, 1), "a halted endpoint");
	await device.controlOut({ ...halt, request: CLEAR_FEATURE });
	await checkEcho(device, endpoints, 100);
}

async function checkEcho(device: UsbDevice, { input, output }: Endpoints, size: number) {
	const data = createPattern(size);
	await device.write(output, data);
	compare(await device.read(input, size + 1), data, "bulk");
}

async function expectStall(transfer: Promise<unknown>, name: string) {
	const isStalled = await transfer.then(() => false, error => {
		if (error instanceof UsbStallError)
			return true;
		throw error;
	});
	if (!isStalled)
		throw new Error(`${name} does not stall`);
}

function createPattern(size: number) {
	return Buffer.from(Array.from({ length: size }, (_, i) => (i * 7 + (i >> 8)) & 0xFF));
}

function compare(actual: Buffer, expected: Buffer, name: string) {
	if (actual.length != expected.length)
		throw new Error(`${name}: ${expected.length} bytes went out, ${actual.length} came back`);
	const offset = expected.findIndex((byte, i) => byte != actual[i]);
	if (offset >= 0)
		throw new Error(`${name}: byte ${offset} of ${expected.length} is ${actual[offset]} instead of ${expected[offset]}`);
}
