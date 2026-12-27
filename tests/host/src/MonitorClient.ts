import { once } from "node:events";
import { createConnection, type Socket } from "node:net";
import { createInterface, type Interface } from "node:readline";
import { setTimeout as delay } from "node:timers/promises";

const CONNECT_TIMEOUT_MS = 15000;
const CONNECT_RETRY_MS = 50;
const REPLY_TIMEOUT_MS = 30000;

interface Reply {
	return?: unknown;
	error?: { desc: string };
}

/** The QEMU machine protocol. The commands run one at a time. */
export class MonitorClient {
	readonly #socket: Socket;
	readonly #lines: Interface;

	private constructor(socket: Socket) {
		this.#socket = socket;
		this.#lines = createInterface(socket);
		/* A phone that switches itself off ends the emulator, so a lost monitor is not an error. */
		this.#lines.on("error", () => {});
	}

	static async connect(path: string, signal: AbortSignal) {
		const socket = await connectSocket(path, signal);
		socket.on("error", () => {});
		const client = new MonitorClient(socket);
		await client.execute("qmp_capabilities");
		return client;
	}

	async execute(command: string, args: Record<string, unknown> = {}) {
		const reply = this.#waitForReply(command);
		this.#socket.write(`${JSON.stringify({ execute: command, arguments: args })}\n`);
		return reply;
	}

	close() {
		this.#lines.close();
		this.#socket.destroy();
	}

	async #waitForReply(command: string) {
		return new Promise<unknown>((resolve, reject) => {
			const finish = () => {
				clearTimeout(timeout);
				this.#lines.off("line", onLine);
			};
			const timeout = setTimeout(() => {
				finish();
				reject(new Error(`the emulator did not answer ${command}`));
			}, REPLY_TIMEOUT_MS);
			const onLine = (line: string) => {
				const reply = JSON.parse(line) as Reply;
				if (reply.error) {
					finish();
					reject(new Error(`${command}: ${reply.error.desc}`));
				} else if ("return" in reply) {
					finish();
					resolve(reply.return);
				}
			};
			this.#lines.on("line", onLine);
		});
	}
}

/** The emulator creates the socket file a moment before it listens. */
async function connectSocket(path: string, signal: AbortSignal) {
	const deadline = performance.now() + CONNECT_TIMEOUT_MS;
	for (;;) {
		signal.throwIfAborted();
		const socket = createConnection(path);
		try {
			await once(socket, "connect");
			return socket;
		} catch (error) {
			if (performance.now() > deadline)
				throw error;
			await delay(CONNECT_RETRY_MS);
		}
	}
}
