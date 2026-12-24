import { spawn, type ChildProcess } from "node:child_process";
import { once } from "node:events";
import { closeSync, openSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { setTimeout as delay } from "node:timers/promises";

import { ROOT } from "./paths.ts";

const SERIAL_TIMEOUT_MS = 10000;
const STOP_TIMEOUT_MS = 5000;

export class Emulator {
	readonly serialPath: string;
	readonly #process: ChildProcess;

	private constructor(process: ChildProcess, serialPath: string) {
		this.#process = process;
		this.serialPath = serialPath;
	}

	static async start(fullflash: string, logPath: string, options: string[]) {
		const log = openSync(logPath, "w");
		const child = spawn(join(ROOT, "tools/run.sh"), [fullflash, "pty", ...options], {
			detached: true,
			stdio: ["ignore", log, log],
		});
		closeSync(log);
		await once(child, "spawn");

		const deadline = performance.now() + SERIAL_TIMEOUT_MS;
		while (isRunning(child) && performance.now() < deadline) {
			const serialPath = /char device redirected to (\S+)/.exec(readFileSync(logPath, "utf8"))?.[1];
			if (serialPath)
				return new Emulator(child, serialPath);
			await delay(50);
		}
		await stopProcessGroup(child);
		throw new Error(`the emulator did not open its serial port, see ${logPath}`);
	}

	async stop() {
		await stopProcessGroup(this.#process);
	}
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
