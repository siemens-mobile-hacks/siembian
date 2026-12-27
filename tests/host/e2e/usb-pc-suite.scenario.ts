import type { Phone } from "../src/Phone.ts";
import type { Scenario } from "../src/Scenario.ts";
import { UsbDevice } from "../src/UsbDevice.ts";
import { startToDesktop } from "./steps.ts";

const SET_CONFIGURATION = 9;
const SET_INTERFACE = 11;
const TYPE_STANDARD_DEVICE_OUT = 0x00;
const TYPE_STANDARD_INTERFACE_OUT = 0x01;

/* The second alternate setting of a data interface has its endpoints. */
const PHONET = { interface: 2, input: 1, output: 2 };
const OBEX = { interface: 4, input: 3, output: 4 };
const MAX_TRANSFER = 512;

const PHONET_MEDIA_USB = 0x1B;
const PHONET_HOST = 0x00;
const PHONET_COMPUTER = 0x10;
/** The length in the header does not count the bytes up to itself. */
const PHONET_UNCOUNTED_BYTES = 6;
const PHONE_INFORMATION = 0x1B;
const PHONE_CONTROL = 0x15;
const IMEI_REQUEST = Buffer.from([0x00, 0x41, 0x00, 0x00, 0x00]);
const POWER_OFF_REQUEST = Buffer.from([0x03, 0x00, 0x00]);
const POWER_OFF_ACCEPTED = Buffer.from([0x66, 0x00, 0x00]);

const ACM_INTERFACE = 7;
const TYPE_CLASS_INTERFACE_IN = 0xA1;
const TYPE_CLASS_INTERFACE_OUT = 0x21;
const SET_LINE_CODING = 0x20;
const GET_LINE_CODING = 0x21;
/** 9600 baud, 1 stop bit, no parity, 8 data bits. */
const LINE_CODING = Buffer.from([0x80, 0x25, 0x00, 0x00, 0, 0, 8]);

const OBEX_CONNECT = Buffer.from([0x80, 0x00, 0x07, 0x10, 0x00, 0x20, 0x00]);
const OBEX_SUCCESS = 0xA0;

const scenario: Scenario = {
	async run(phone) {
		await startToDesktop(phone);
		const imei = await phone.hti.getImei();
		await phone.plugUsbCable("PC Suite", "OK", "activated");
		await phone.waitForText("PC Suite");
		await phone.pressSoftKey("OK");
		await phone.waitForText("activated");
		await usePcSuite(phone, imei);

		await phone.plugDataCable();
		await phone.waitForText("No cal. entries for today");
	},
};
export default scenario;

async function usePcSuite(phone: Phone, imei: string) {
	const device = await UsbDevice.connect(phone.usbPort);
	try {
		await device.controlOut({ type: TYPE_STANDARD_DEVICE_OUT, request: SET_CONFIGURATION, value: 1 });
		for (const link of [PHONET, OBEX])
			await device.controlOut({
				type: TYPE_STANDARD_INTERFACE_OUT,
				request: SET_INTERFACE,
				value: 1,
				index: link.interface,
			});
		await checkPhonet(device, imei);
		await checkModemPort(device);
		await checkObex(device);
	} finally {
		/* The emulator resets the bus when the connection closes, so the cable goes first. */
		await phone.unplugCable();
		device.close();
	}
}

async function checkPhonet(device: UsbDevice, imei: string) {
	/* Two programs on the computer get their own answers. */
	for (const { program, transaction } of [{ program: 5, transaction: 1 }, { program: 7, transaction: 4 }]) {
		const answer = await requestPhonet(device, PHONE_INFORMATION, program, transaction, IMEI_REQUEST);
		if (!answer.includes(imei))
			throw new Error(`program ${program} gets ${answer.toString("hex")} instead of the IMEI ${imei}`);
		const powerOff = await requestPhonet(device, PHONE_CONTROL, program, transaction, POWER_OFF_REQUEST);
		if (!powerOff.equals(POWER_OFF_ACCEPTED))
			throw new Error(`program ${program} gets ${powerOff.toString("hex")} to the request to switch off`);
	}
}

/** Sends the message and its data and returns those of the answer. */
async function requestPhonet(
	device: UsbDevice,
	resource: number,
	program: number,
	transaction: number,
	message: Buffer,
) {
	const header = Buffer.from([PHONET_MEDIA_USB, PHONET_HOST, PHONET_COMPUTER, resource, 0, 0, 0, program, transaction]);
	header.writeUInt16BE(header.length + message.length - PHONET_UNCOUNTED_BYTES, 4);
	await device.write(PHONET.output, Buffer.concat([header, message]));
	const answer = await device.read(PHONET.input, MAX_TRANSFER);
	const expected = [PHONET_COMPUTER, PHONET_HOST, resource, program, transaction];
	const actual = [answer[1], answer[2], answer[3], answer[6], answer[8]];
	if (expected.some((value, i) => value != actual[i]))
		throw new Error(`the answer is addressed to ${actual.join(", ")} instead of ${expected.join(", ")}`);
	return answer.subarray(header.length);
}

async function checkModemPort(device: UsbDevice) {
	const setup = { index: ACM_INTERFACE };
	await device.controlOut({ ...setup, type: TYPE_CLASS_INTERFACE_OUT, request: SET_LINE_CODING }, LINE_CODING);
	const coding = await device.controlIn({
		...setup,
		type: TYPE_CLASS_INTERFACE_IN,
		request: GET_LINE_CODING,
	}, LINE_CODING.length);
	if (!coding.equals(LINE_CODING))
		throw new Error(`the modem port is set to ${coding.toString("hex")} instead of ${LINE_CODING.toString("hex")}`);
}

async function checkObex(device: UsbDevice) {
	await device.write(OBEX.output, OBEX_CONNECT);
	const answer = await device.read(OBEX.input, MAX_TRANSFER);
	if (answer[0] != OBEX_SUCCESS)
		throw new Error(`the OBEX server answers ${answer.toString("hex")} to a connection`);
}
