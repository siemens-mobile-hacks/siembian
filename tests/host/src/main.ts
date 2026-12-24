import { readFileSync } from "node:fs";
import { join } from "node:path";
import { parseArgs } from "node:util";

import { AsyncSerialPort, Preloader89, Preloader89Error } from "@sie-js/serial";

import { Emulator } from "./Emulator.ts";
import { HostCommands } from "./HostCommands.ts";
import { ROOT } from "./paths.ts";
import { TapReport } from "./TapReport.ts";

const RAM_IMAGE = join(ROOT, "build/rom/tests.img");
const NOR_IMAGE = join(ROOT, "build/simba-tests.bin");
const RAM_ADDRESS = 0xB0000000;
const NOR_SPEED = 115200;
const RAM_SPEED = 1625000;
const POWER_OFF_MS = 3000;
const DEFAULT_TIMEOUT_S = 120;

const USAGE = `Run the low-level test image of tools/build-tests.sh.
usage: test.sh [--nor | --phone SERIAL] [--timeout SECONDS]
  By default the image starts in QEMU from RAM, loaded through preloader89.
  --nor              start the same image in QEMU from the flash
  --phone SERIAL     start the image from RAM on the phone behind this serial port
  --timeout SECONDS  limit for the whole run (${DEFAULT_TIMEOUT_S})`;

const { values: options } = parseArgs({
	options: {
		nor: { type: "boolean", default: false },
		phone: { type: "string" },
		timeout: { type: "string", default: String(DEFAULT_TIMEOUT_S) },
		help: { type: "boolean", short: "h", default: false },
	},
});
const timeoutS = Number(options.timeout);
if (options.help) {
	console.log(USAGE);
	process.exit(0);
}
if ((options.nor && options.phone) || !(timeoutS > 0)) {
	console.error(USAGE);
	process.exit(2);
}

const interrupt = new AbortController();
process.once("SIGINT", () => interrupt.abort());
process.once("SIGTERM", () => interrupt.abort());
const stop = AbortSignal.any([interrupt.signal, AbortSignal.timeout(timeoutS * 1000)]);

const emulator = options.phone ? undefined : await Emulator.start(
	NOR_IMAGE,
	join(ROOT, "build", options.nor ? "tests-nor.log" : "tests-ram.log"),
	options.nor ? [] : ["--wait-for-serial"]
);
let failure: string | undefined;
try {
	const path = options.phone ?? emulator!.serialPath;
	const port = new AsyncSerialPort({ path, baudRate: NOR_SPEED, hupcl: false });
	await port.open();
	try {
		await port.setSignals({ dtr: false, rts: false, brk: false });
		if (options.nor || await startFromRam(port)) {
			failure = await runTests(port);
		} else {
			failure = "the phone did not answer";
		}
	} finally {
		await port.close();
	}
} finally {
	await emulator?.stop();
}
if (interrupt.signal.aborted)
	failure = "interrupted";
if (failure)
	console.error(`Tests FAILED: ${failure}`);
process.exitCode = failure ? 1 : 0;

async function startFromRam(port: AsyncSerialPort) {
	const image = readFileSync(RAM_IMAGE);
	const preloader = new Preloader89(port);
	console.error("Waiting for the phone");
	if (!await connectPreloader(preloader))
		return false;
	console.error(`Loading ${image.length} bytes`);
	await preloader.setSpeed(RAM_SPEED);
	await preloader.writeMemory(RAM_ADDRESS, image);
	await preloader.execute(RAM_ADDRESS, RAM_ADDRESS, image);
	return true;
}

/** Noise on the line of an unconnected phone can look like an answer, so a failed attempt is repeated. */
async function connectPreloader(preloader: Preloader89) {
	while (!stop.aborted) {
		try {
			await preloader.connect({ platform: "siemens", signal: stop });
			return true;
		} catch (error) {
			if (!(error instanceof Preloader89Error))
				throw error;
			if (!stop.aborted)
				console.error(`No connection yet: ${error.message}`);
		}
	}
	return false;
}

async function runTests(port: AsyncSerialPort) {
	const report = new TapReport();
	const commands = new HostCommands(port);
	let pending = "";
	while (report.remaining != 1) {
		const data = await port.readNextChunk(stop);
		if (!data)
			return report.failure;
		pending += data.toString();
		while (report.remaining != 1 && pending.includes("\n")) {
			const end = pending.indexOf("\n");
			const line = pending.slice(0, end).replace(/\r$/, "");
			pending = pending.slice(end + 1);
			console.log(line);
			report.addLine(line);
			if (report.isAborted)
				return report.failure;
			const problem = await commands.run(line);
			if (problem) {
				console.log(`# host: ${problem}`);
				report.addHostProblem(problem);
			}
		}
	}

	/* The last test of the plan is the power off. A phone that is off cannot report it. */
	const output = (pending + await readUntilPowerOff(port)).replaceAll("\0", "");
	if (output)
		console.log(output);
	const result = `${output ? "not " : ""}ok ${report.nextNumber} - power off`;
	console.log(result);
	report.addLine(result);
	return report.failure;
}

async function readUntilPowerOff(port: AsyncSerialPort) {
	const timeout = AbortSignal.timeout(POWER_OFF_MS);
	let output = "";
	try {
		for (let data = await port.readNextChunk(timeout); data; data = await port.readNextChunk(timeout))
			output += data.toString();
	} catch (error) {
		/* QEMU exits and closes the port when the phone powers off. */
		if (!(error instanceof Error && "disconnected" in error && error.disconnected))
			throw error;
	}
	return output;
}
