import { execFileSync } from "node:child_process";
import { rmSync } from "node:fs";

const CARD_KIB = 64 * 1024;
/* Symbian marks the card in the slot as not unmounted, and mtools rejects such a FAT. */
const MTOOLS_ENVIRONMENT = { ...process.env, MTOOLS_SKIP_CHECK: "1" };

/** Creates the image of an empty FAT card. */
export function createCard(path: string) {
	rmSync(path, { force: true });
	execFileSync("mkfs.fat", ["-C", "-F", "16", path, String(CARD_KIB)], { stdio: "ignore" });
}

export function copyToCard(card: string, source: string, name: string) {
	execFileSync("mcopy", ["-i", card, source, `::/${name}`], { env: MTOOLS_ENVIRONMENT });
}

/** Reads a file from the image, also while the phone uses it. */
export function readFromCard(card: string, name: string) {
	return execFileSync("mcopy", ["-n", "-i", card, `::/${name}`, "-"], { env: MTOOLS_ENVIRONMENT });
}

/** Returns the paths of the files in a folder. */
export function listCard(card: string, folder: string) {
	const list = execFileSync("mdir", ["-b", "-i", card, `::/${folder}/`], { env: MTOOLS_ENVIRONMENT, encoding: "utf8" });
	return list.split("\n").filter(line => line.startsWith("::/")).map(line => line.slice("::/".length));
}
