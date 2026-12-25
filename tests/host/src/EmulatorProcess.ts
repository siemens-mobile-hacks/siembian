import { spawn, type ChildProcess } from "node:child_process";
import { once } from "node:events";
import { closeSync, openSync, readFileSync, rmSync } from "node:fs";
import { join } from "node:path";
import { setTimeout as delay } from "node:timers/promises";

import { MonitorClient } from "./MonitorClient.ts";
import { Screenshot } from "./Screenshot.ts";
import { ROOT } from "./paths.ts";

const STOP_TIMEOUT_MS = 5000;
const KEY_PRESS_MS = 100;

export interface EmulatorProcessOptions {
	fullflash: string;
	/** The file for USART0, or pty for a new pseudo terminal. */
	serial: string;
	/** Start of the paths of the files that belong to this run. */
	runPath: string;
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

	static async start({ fullflash, serial, runPath, args, qemuArgs }: EmulatorProcessOptions) {
		const monitorPath = `${runPath}.qmp`;
		rmSync(monitorPath, { force: true });
		const log = openSync(getLogPath(runPath), "w");
		const child = spawn(join(ROOT, "tools/run.sh"), [
			fullflash, serial, ...args, "--", "-qmp", `unix:${monitorPath},server=on,wait=off`, ...qemuArgs,
		], {
			detached: true,
			stdio: ["ignore", log, log],
			env: { ...process.env, SIMBA_SIM: "virtual" },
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

	readLog() {
		return readFileSync(this.logPath, "utf8");
	}

	/** Presses or releases a key of the PC keyboard, named as in the QEMU QKeyCode list. */
	async setKeyDown(key: string, down: boolean) {
		const event = { type: "key", data: { down, key: { type: "qcode", data: key } } };
		await this.monitor.execute("input-send-event", { events: [event] });
	}

	async pressKey(key: string) {
		await this.setKeyDown(key, true);
		await delay(KEY_PRESS_MS);
		await this.setKeyDown(key, false);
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
