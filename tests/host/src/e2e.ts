import { copyFileSync, existsSync, mkdirSync, readdirSync, renameSync, statSync } from "node:fs";
import { basename, join } from "node:path";
import { parseArgs } from "node:util";

import { Phone } from "./Phone.ts";
import type { Scenario } from "./Scenario.ts";
import { ROOT } from "./paths.ts";

const IMAGE = join(ROOT, "build/simba-hybrid-rm170-e2e-sg2-16m.bin");
const SCENARIOS = join(ROOT, "tests/host/e2e");
const RUNS = join(ROOT, "build/e2e");
const PREPARED_IMAGE = join(RUNS, "prepared.bin");
const FIRST_START = "first-start";
const PARALLEL_RUNS = 4;

const USAGE = `Run the user scenarios of tests/host/e2e in the RM-170 image of tools/build-hybrid.sh --rm170-e2e, in QEMU.
usage: e2e.sh [SCENARIO...]
  ${FIRST_START} prepares the flash for the other scenarios. It runs when it is selected or when the image is new.`;

const { values: options, positionals: selected } = parseArgs({
	allowPositionals: true,
	options: { help: { type: "boolean", short: "h", default: false } },
});
if (options.help) {
	console.log(USAGE);
	process.exit(0);
}

const available = readdirSync(SCENARIOS).filter(file => file.endsWith(".scenario.ts"))
	.map(file => basename(file, ".scenario.ts"));
const unknown = selected.filter(name => !available.includes(name));
if (unknown.length) {
	console.error(`No scenario ${unknown.join(", ")}. There are ${available.join(", ")}`);
	process.exit(2);
}
const names = new Set(selected.length ? selected : available);
if (!isPrepared())
	names.add(FIRST_START);

mkdirSync(RUNS, { recursive: true });
const running = new Set<Phone>();
let interrupted = false;
process.once("SIGINT", stopAll);
process.once("SIGTERM", stopAll);

console.log(`1..${names.size}`);
let finished = 0;
let failures = 0;
if (names.delete(FIRST_START)) {
	const flash = await runScenario(FIRST_START, IMAGE);
	if (flash)
		renameSync(flash, PREPARED_IMAGE);
	else
		names.clear();
}
const queue = [...names];
await Promise.all(Array.from({ length: PARALLEL_RUNS }, async () => {
	for (let name = queue.shift(); name && !interrupted; name = queue.shift())
		await runScenario(name, PREPARED_IMAGE);
}));
process.exitCode = failures || interrupted ? 1 : 0;

function isPrepared() {
	return existsSync(PREPARED_IMAGE) && statSync(PREPARED_IMAGE).mtimeMs > statSync(IMAGE).mtimeMs;
}

/** Runs a scenario on a copy of the image. Returns the path of the used copy if the scenario passed. */
async function runScenario(name: string, image: string) {
	const runPath = join(RUNS, name);
	const flash = `${runPath}.bin`;
	const startedAt = performance.now();
	let problem: string | undefined;
	try {
		const { default: scenario } = await import(join(SCENARIOS, `${name}.scenario.ts`)) as { default: Scenario };
		copyFileSync(image, flash);
		await runWithPhone(scenario, new Phone(flash, runPath, scenario.configure?.(runPath) ?? {}));
	} catch (error) {
		problem = error instanceof Error ? error.message : String(error);
	}
	const seconds = ((performance.now() - startedAt) / 1000).toFixed(0);
	console.log(`${problem ? "not " : ""}ok ${++finished} - ${name} # ${seconds} s`);
	if (!problem)
		return flash;
	failures++;
	console.log(`  # ${problem}\n  # see ${runPath}-screen.ppm and ${runPath}.log`);
	return undefined;
}

async function runWithPhone(scenario: Scenario, phone: Phone) {
	running.add(phone);
	try {
		await scenario.run(phone);
	} finally {
		await phone.stop();
		running.delete(phone);
	}
}

function stopAll() {
	interrupted = true;
	for (const phone of running)
		void phone.stop();
}
