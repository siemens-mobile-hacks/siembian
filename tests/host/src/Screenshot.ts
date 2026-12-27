import { readFileSync } from "node:fs";

import type { TextImage } from "./TextImage.ts";

/* The panel shows 65536 colours, so the lowest bits of a channel are lost. */
const CHANNEL_TOLERANCE = 8;
const BMP_PIXELS_OFFSET = 10;
const BMP_WIDTH_OFFSET = 18;
const BMP_HEIGHT_OFFSET = 22;
const BMP_DEPTH_OFFSET = 28;
const BMP_DEPTH = 24;
const BMP_ROW_ALIGNMENT = 4;

export interface Rectangle {
	left: number;
	top: number;
	right: number;
	bottom: number;
}

/** An image of the screen or of a part of it. */
export class Screenshot {
	readonly width: number;
	readonly height: number;
	readonly #pixels: Buffer;

	private constructor(width: number, height: number, pixels: Buffer) {
		this.width = width;
		this.height = height;
		this.#pixels = pixels;
	}

	/** Loads a binary PPM file, the format of the screenshots of QEMU. */
	static load(path: string) {
		const file = readFileSync(path);
		const header = /^P6\s+(\d+)\s+(\d+)\s+255\s/.exec(file.toString("ascii", 0, 64));
		if (!header)
			throw new Error(`${path} is not a PPM screenshot`);
		const width = Number(header[1]);
		const height = Number(header[2]);
		return new Screenshot(width, height, file.subarray(header[0].length));
	}

	/** Decodes a BMP file, the format of the images of HTI. Its last row comes first and its pixels are BGR. */
	static decodeBmp(file: Buffer) {
		if (file.toString("ascii", 0, 2) != "BM" || file.readUInt16LE(BMP_DEPTH_OFFSET) != BMP_DEPTH)
			throw new Error(`HTI sent no image of ${BMP_DEPTH} bits per pixel`);
		const width = file.readInt32LE(BMP_WIDTH_OFFSET);
		const height = file.readInt32LE(BMP_HEIGHT_OFFSET);
		const rowBytes = Math.ceil(width * 3 / BMP_ROW_ALIGNMENT) * BMP_ROW_ALIGNMENT;
		const pixels = Buffer.alloc(width * height * 3);
		for (let y = 0; y < height; y++) {
			const row = file.readUInt32LE(BMP_PIXELS_OFFSET) + (height - 1 - y) * rowBytes;
			for (let x = 0; x < width; x++)
				pixels.writeUIntBE(file.readUIntLE(row + x * 3, 3), (y * width + x) * 3, 3);
		}
		return new Screenshot(width, height, pixels);
	}

	getPixel(x: number, y: number) {
		return this.#pixels.readUIntBE((y * this.width + x) * 3, 3);
	}

	/** Tells whether this image is a part of the other one. */
	isPartOf(whole: Screenshot, left: number, top: number) {
		for (let y = 0; y < this.height; y++) {
			for (let x = 0; x < this.width; x++) {
				if (!isSameColor(this.getPixel(x, y), whole.getPixel(left + x, top + y)))
					return false;
			}
		}
		return true;
	}

	hasColor(color: number, { left, top, right, bottom }: Rectangle) {
		if (right > this.width || bottom > this.height)
			return false;
		for (let y = top; y < bottom; y++) {
			for (let x = left; x < right; x++) {
				if (!isSameColor(this.getPixel(x, y), color))
					return false;
			}
		}
		return true;
	}

	/** Finds text of one colour on any background, not above the first row. Returns its top left corner. */
	findText(text: TextImage, firstRow: number) {
		for (let top = firstRow; top + text.height <= this.height; top++) {
			for (let left = 0; left + text.width <= this.width; left++) {
				if (this.#hasText(text, left, top))
					return { left, top };
			}
		}
		return undefined;
	}

	#hasText(text: TextImage, left: number, top: number) {
		const color = this.getPixel(left + text.inked[0]!.x, top + text.inked[0]!.y);
		return text.inked.every(({ x, y }) => isSameColor(this.getPixel(left + x, top + y), color))
			&& text.blank.every(({ x, y }) => !isSameColor(this.getPixel(left + x, top + y), color));
	}
}

function isSameColor(first: number, second: number) {
	return [16, 8, 0].every(shift => Math.abs(((first >> shift) & 0xFF) - ((second >> shift) & 0xFF)) < CHANNEL_TOLERANCE);
}
