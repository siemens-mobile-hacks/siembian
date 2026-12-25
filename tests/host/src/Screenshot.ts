import { readFileSync } from "node:fs";

/* The panel shows 65536 colours, so the lowest bits of a channel are lost. */
const CHANNEL_TOLERANCE = 8;

export interface Rectangle {
	left: number;
	top: number;
	right: number;
	bottom: number;
}

/** A screen of the emulator as a binary PPM file. */
export class Screenshot {
	readonly width: number;
	readonly height: number;
	readonly #pixels: Buffer;

	private constructor(width: number, height: number, pixels: Buffer) {
		this.width = width;
		this.height = height;
		this.#pixels = pixels;
	}

	static load(path: string) {
		const file = readFileSync(path);
		const header = /^P6\s+(\d+)\s+(\d+)\s+255\s/.exec(file.toString("ascii", 0, 64));
		if (!header)
			throw new Error(`${path} is not a PPM screenshot`);
		const width = Number(header[1]);
		const height = Number(header[2]);
		return new Screenshot(width, height, file.subarray(header[0].length));
	}

	hasColor(color: number, { left, top, right, bottom }: Rectangle) {
		if (right > this.width || bottom > this.height)
			return false;
		for (let y = top; y < bottom; y++) {
			for (let x = left; x < right; x++) {
				const offset = (y * this.width + x) * 3;
				const pixel = this.#pixels.readUIntBE(offset, 3);
				if (!isSameColor(pixel, color))
					return false;
			}
		}
		return true;
	}
}

function isSameColor(first: number, second: number) {
	return [16, 8, 0].every(shift => Math.abs(((first >> shift) & 0xFF) - ((second >> shift) & 0xFF)) < CHANNEL_TOLERANCE);
}
