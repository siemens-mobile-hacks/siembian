import assert from "node:assert/strict";
import test from "node:test";
import { captureRamResult } from "./ram-result.mjs";

const drive = "TextShell RAM drive check 0\r\n";
const reuse = "TextShell L2 reuse check 0\r\n";

async function replay(...chunks) {
	const input = chunks.map(chunk => Buffer.from(chunk));
	const output = [];
	await captureRamResult({ readNextChunk: async () => input.shift() }, new AbortController().signal, {
		write: data => output.push(data),
	});
	return Buffer.concat(output).toString();
}

test("preserve raw UART and recognize results across reads", async () => {
	const text = "\0" + drive + reuse + "\0";
	assert.equal(await replay(...text), text);
});

test("reject stalled, failed and restarted boots", async () => {
	await assert.rejects(replay(), /Missing UART result/);
	await assert.rejects(replay(drive), /Missing UART result/);
	await assert.rejects(replay("TextShell RAM drive check -2\r\n"), /check -2/);
	await assert.rejects(replay(drive, "TextShell L2 reuse check -4\r\n"), /check -4/);
	await assert.rejects(replay(drive, drive, reuse), /Unexpected UART result/);
	await assert.rejects(replay(drive, reuse, "RAM power off returned -5\r\n"), /power off returned -5/);
});
