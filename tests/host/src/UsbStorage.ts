import { setTimeout as delay } from "node:timers/promises";

import { UsbDevice, type BulkEndpoints } from "./UsbDevice.ts";

export const SECTOR_SIZE = 512;

const COMMAND_SIGNATURE = 0x43425355;
const STATUS_SIGNATURE = 0x53425355;
const COMMAND_SIZE = 31;
const STATUS_SIZE = 13;
const COMMAND_BLOCK_OFFSET = 15;
const DIRECTION_OUT = 0x00;
const DIRECTION_IN = 0x80;
const STATUS_PASSED = 0;
const TEST_UNIT_READY = 0x00;
const REQUEST_SENSE = 0x03;
const READ_CAPACITY = 0x25;
const READ = 0x28;
const WRITE = 0x2A;
const SENSE_SIZE = 18;
const CAPACITY_SIZE = 8;
const READY_TIMEOUT_MS = 10000;
const READY_POLL_MS = 200;

/** The memory card of the phone as a USB disk: SCSI commands over the bulk-only transport. */
export class UsbStorage {
	readonly #device: UsbDevice;
	readonly #endpoints: BulkEndpoints;
	#tag = 0;

	private constructor(device: UsbDevice, endpoints: BulkEndpoints) {
		this.#device = device;
		this.#endpoints = endpoints;
	}

	/** Waits until the phone offers its card. */
	static async connect(port: number) {
		const device = await UsbDevice.connect(port);
		try {
			const storage = new UsbStorage(device, await device.configure());
			await storage.#waitUntilReady();
			return storage;
		} catch (error) {
			device.close();
			throw error;
		}
	}

	/** Returns the size of the card in sectors. */
	async readCapacity() {
		const capacity = await this.#read(Buffer.from([READ_CAPACITY, 0, 0, 0, 0, 0, 0, 0, 0, 0]), CAPACITY_SIZE);
		const sectorSize = capacity.readUInt32BE(4);
		if (sectorSize != SECTOR_SIZE)
			throw new Error(`the sectors of the card have ${sectorSize} bytes`);
		return capacity.readUInt32BE(0) + 1;
	}

	async readSectors(first: number, count: number) {
		return this.#read(encodeTransfer(READ, first, count), count * SECTOR_SIZE);
	}

	async writeSectors(first: number, data: Buffer) {
		const block = encodeTransfer(WRITE, first, data.length / SECTOR_SIZE);
		await this.#sendCommand(block, data.length, DIRECTION_OUT);
		await this.#device.write(this.#endpoints.output, data);
		await this.#expectSuccess(block);
	}

	close() {
		this.#device.close();
	}

	/** The first command after a connection reports the new card as an error, which REQUEST SENSE clears. */
	async #waitUntilReady() {
		const deadline = performance.now() + READY_TIMEOUT_MS;
		while (performance.now() < deadline) {
			await this.#sendCommand(Buffer.from([TEST_UNIT_READY, 0, 0, 0, 0, 0]), 0, DIRECTION_OUT);
			if (await this.#readStatus() == STATUS_PASSED)
				return;
			await this.#read(Buffer.from([REQUEST_SENSE, 0, 0, 0, SENSE_SIZE, 0]), SENSE_SIZE);
			await delay(READY_POLL_MS);
		}
		throw new Error("the USB disk is not ready");
	}

	async #read(block: Buffer, length: number) {
		await this.#sendCommand(block, length, DIRECTION_IN);
		const data = await this.#device.read(this.#endpoints.input, length);
		await this.#expectSuccess(block);
		if (data.length != length)
			throw new Error(`the USB disk sent ${data.length} bytes instead of ${length}`);
		return data;
	}

	async #sendCommand(block: Buffer, length: number, direction: number) {
		const command = Buffer.alloc(COMMAND_SIZE);
		command.writeUInt32LE(COMMAND_SIGNATURE, 0);
		command.writeUInt32LE(++this.#tag, 4);
		command.writeUInt32LE(length, 8);
		command.writeUInt8(direction, 12);
		command.writeUInt8(block.length, 14);
		block.copy(command, COMMAND_BLOCK_OFFSET);
		await this.#device.write(this.#endpoints.output, command);
	}

	async #expectSuccess(block: Buffer) {
		const status = await this.#readStatus();
		if (status != STATUS_PASSED)
			throw new Error(`the USB disk ends the command 0x${block[0]!.toString(16)} with ${status}`);
	}

	async #readStatus() {
		const status = await this.#device.read(this.#endpoints.input, STATUS_SIZE);
		if (status.length != STATUS_SIZE || status.readUInt32LE(0) != STATUS_SIGNATURE || status.readUInt32LE(4) != this.#tag)
			throw new Error(`the USB disk sent an unexpected status ${status.toString("hex")}`);
		return status.readUInt8(12);
	}
}

function encodeTransfer(operation: number, first: number, count: number) {
	const block = Buffer.alloc(10);
	block.writeUInt8(operation, 0);
	block.writeUInt32BE(first, 2);
	block.writeUInt16BE(count, 7);
	return block;
}
