#!/usr/bin/env node
import { captureRamResult } from "./ram-result.mjs";
import { statSync } from "node:fs";
import { createRequire } from "node:module";
import { resolve } from "node:path";
import { pathToFileURL } from "node:url";

const host = resolve(import.meta.dirname, "../../pmb887x-emu/bsp/host");
const require = createRequire(resolve(host, "package.json"));
const { register } = await import(pathToFileURL(require.resolve("tsx/esm/api")));
register();
const { loadPayload } = await import(resolve(host, "src/boot.ts"));
const { DEFAULT_FORMAT, findSerialAdapter, openPort } = await import(resolve(host, "src/serial.ts"));

const payloadPath = resolve(import.meta.dirname, "../build/rom/sg2-ram.img");
if (statSync(payloadPath).size > 0x200000)
	throw new Error("RAM image exceeds 2 MiB");

const devicePath = process.argv[2] ?? (await findSerialAdapter()).path;
const port = await openPort(devicePath, 115200, DEFAULT_FORMAT);
try {
	await loadPayload(port, {
		payloadPath,
		devicePath,
		platform: "siemens",
		writeAddress: 0xb0000000,
		execAddress: 0xb0000000,
		speed: 1625000,
	});
	await captureRamResult(port, AbortSignal.timeout(15000), process.stdout);
} finally {
	await port.close();
}
