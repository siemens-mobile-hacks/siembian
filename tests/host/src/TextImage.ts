import type { Screenshot } from "./Screenshot.ts";

/* The edges of the letters are smooth: only the pixels that are nearly black or nearly white are certain. */
const INKED_MAX = 0x18;
const BLANK_MIN = 0xF8;

interface Point {
	x: number;
	y: number;
}

/** The shape of a text, taken from an image of black letters on white. */
export class TextImage {
	readonly width: number;
	readonly height: number;
	readonly inked: Point[] = [];
	readonly blank: Point[] = [];

	constructor(image: Screenshot) {
		this.width = image.width;
		this.height = image.height;
		for (let y = 0; y < image.height; y++) {
			for (let x = 0; x < image.width; x++) {
				const level = image.getPixel(x, y) & 0xFF;
				if (level <= INKED_MAX) {
					this.inked.push({ x, y });
				} else if (level >= BLANK_MIN) {
					this.blank.push({ x, y });
				}
			}
		}
	}
}
