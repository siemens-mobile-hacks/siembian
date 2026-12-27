import { spawn, type ChildProcess } from "node:child_process";
import { once } from "node:events";
import { closeSync, openSync, readFileSync, rmSync } from "node:fs";
import { join } from "node:path";
import { setTimeout as delay } from "node:timers/promises";

import { MonitorClient } from "./MonitorClient.ts";
import { Screenshot } from "./Screenshot.ts";
import { ROOT } from "./paths.ts";

const STOP_TIMEOUT_MS = 5000;
const CONNECTOR = "/machine/peripheral/IO_CONNECTOR";
const SLIDER = "/machine/peripheral/SLIDER";
const PMIC = "/machine/peripheral/PMIC";
const KEY_PRESS_MS = 100;
/* STM_TIM0, which Simba runs at 1 MHz. */
const GUEST_CLOCK = 0xF4B00010;
const RESTART_TIMEOUT_MS = 120000;
const RESTART_POLL_MS = 200;
const SERIAL_TIMEOUT_MS = 10000;
const SERIAL_POLL_MS = 50;

export interface EmulatorProcessOptions {
	fullflash: string;
	/** The file for USART0, or pty for a new pseudo terminal. */
	serial: string;
	/** Start of the paths of the files that belong to this run. */
	runPath: string;
	hasSim: boolean;
	args: string[];
	qemuArgs: string[];
}

/** One run of tools/run.sh and its monitor. */
export class EmulatorProcess {
	readonly monitor: MonitorClient;
	readonly logPath: string;
	readonly #process: ChildProcess;
	readonly #runPath: string;

	private constructor(process: ChildProcess, monitor: MonitorClient, runPath: string) {
		this.#process = process;
		this.monitor = monitor;
		this.logPath = getLogPath(runPath);
		this.#runPath = runPath;
	}

	static async start({ fullflash, serial, runPath, hasSim, args, qemuArgs }: EmulatorProcessOptions) {
		const monitorPath = `${runPath}.qmp`;
		rmSync(monitorPath, { force: true });
		const log = openSync(getLogPath(runPath), "w");
		const child = spawn(join(ROOT, "tools/run.sh"), [
			fullflash, serial, ...args, "--", "-qmp", `unix:${monitorPath},server=on,wait=off`, ...qemuArgs,
		], {
			detached: true,
			stdio: ["ignore", log, log],
			env: { ...process.env, SIMBA_SIM: hasSim ? "virtual" : "none" },
		});
		closeSync(log);
		await once(child, "spawn");
		const exit = new AbortController();
		child.once("exit", () => exit.abort(new Error(`the emulator did not start, see ${getLogPath(runPath)}`)));
		try {
			return new EmulatorProcess(child, await MonitorClient.connect(monitorPath, exit.signal), runPath);
		} catch (error) {
			await stopProcessGroup(child);
			throw error;
		}
	}

	get isRunning() {
		return isRunning(this.#process);
	}

	/** Returns the path of the pseudo terminal behind USART0. */
	async waitForSerial() {
		const deadline = performance.now() + SERIAL_TIMEOUT_MS;
		while (this.isRunning && performance.now() < deadline) {
			const path = /char device redirected to (\S+)/.exec(this.readLog())?.[1];
			if (path)
				return path;
			await delay(SERIAL_POLL_MS);
		}
		throw new Error(`the emulator did not open its serial port, see ${this.logPath}`);
	}

	get usbPort() {
		const port = /USB\/IP listening on \S+:(\d+)/.exec(this.readLog())?.[1];
		if (!port)
			throw new Error(`the emulator did not open its USB port, see ${this.logPath}`);
		return Number(port);
	}

	readLog() {
		return readFileSync(this.logPath, "utf8");
	}

	/** Presses or releases a key of the PC keyboard, named as in the QEMU QKeyCode list. */
	async setKeyDown(key: string, down: boolean) {
		const event = { type: "key", data: { down, key: { type: "qcode", data: key } } };
		await this.monitor.execute("input-send-event", { events: [event] });
	}

	/** QEMU holds the key by the clock of the phone, so a busy host cannot turn a short press into a long one. */
	async pressKey(key: string) {
		await this.monitor.execute("send-key", { keys: [{ type: "qcode", data: key }], "hold-time": KEY_PRESS_MS });
		await delay(KEY_PRESS_MS);
	}

	/** Performs the action and waits until the phone starts again, which sets its clock back. */
	async waitForRestart(restart: () => Promise<void>) {
		const start = await this.readClock();
		await restart();
		const deadline = performance.now() + RESTART_TIMEOUT_MS;
		while (await this.readClock() >= start) {
			if (performance.now() > deadline)
				throw new Error("the phone does not restart");
			await delay(RESTART_POLL_MS);
		}
	}

	/** Plugs an accessory into the connector in place of the present one. */
	async setAccessory(value: string) {
		await this.monitor.execute("qom-set", { path: CONNECTOR, property: "accessory", value });
	}

	async setSliderOpen(value: boolean) {
		await this.monitor.execute("qom-set", { path: SLIDER, property: "open", value });
	}

	async setChargerConnected(value: boolean) {
		await this.monitor.execute("qom-set", { path: PMIC, property: "charger", value });
	}

	async takeScreenshot() {
		const path = `${this.#runPath}-screen.ppm`;
		await this.monitor.execute("screendump", { filename: path });
		return Screenshot.load(path);
	}

	async stop() {
		this.monitor.close();
		await stopProcessGroup(this.#process);
	}

	/** Returns the time of the phone in microseconds. */
	async readClock() {
		const command = { "command-line": `xp /1wx ${GUEST_CLOCK}` };
		const dump = String(await this.monitor.execute("human-monitor-command", command));
		const value = /: (0x[0-9a-f]{8})/.exec(dump)?.[1];
		if (!value)
			throw new Error(`cannot read the clock of the phone: ${dump}`);
		return Number(value);
	}
}

function getLogPath(runPath: string) {
	return `${runPath}.log`;
}

function isRunning(child: ChildProcess) {
	return child.exitCode === null && child.signalCode === null;
}

async function stopProcessGroup(child: ChildProcess) {
	if (child.pid === undefined || !isRunning(child))
		return;
	const exited = once(child, "exit");
	process.kill(-child.pid, "SIGTERM");
	const stopped = await Promise.race([exited.then(() => true), delay(STOP_TIMEOUT_MS, false)]);
	if (!stopped) {
		process.kill(-child.pid, "SIGKILL");
		await exited;
	}
}
