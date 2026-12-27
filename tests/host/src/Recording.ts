import { readFileSync, statSync } from "node:fs";
import { setTimeout as delay } from "node:timers/promises";

const HEADER_BYTES = 44;
const CHANNELS_OFFSET = 22;
const RATE_OFFSET = 24;
const WINDOW_S = 0.02;
const MIN_PURITY = 0.9;
const MIN_AMPLITUDE = 100;
const POLL_MS = 100;
/* In the time of the host, on which the phone can play several times slower. */
const TIMEOUT_MS = 60000;
const SILENCE_MS = 3000;

/** What the phone plays. QEMU writes it into a 16-bit WAV file, which grows only during a sound. */
export class Recording {
	readonly #path: string;

	constructor(runPath: string) {
		this.#path = getPath(runPath);
	}

	/** Returns the arguments of QEMU that make the recording. */
	static getQemuArgs(runPath: string) {
		return ["-audio", `driver=wav,path=${getPath(runPath)}`];
	}

	/** Waits until the phone has played something and is silent again. */
	async waitForEnd() {
		const deadline = performance.now() + TIMEOUT_MS;
		let length = this.#getLength();
		let changedAt = performance.now();
		while (length == 0 || performance.now() - changedAt < SILENCE_MS) {
			if (performance.now() > deadline)
				throw new Error(length ? "the sound does not end" : "the phone plays nothing");
			await delay(POLL_MS);
			if (this.#getLength() != length) {
				length = this.#getLength();
				changedAt = performance.now();
			}
		}
	}

	/** Returns the length in seconds of the longest part that is only this tone. */
	findLongestTone(frequency: number) {
		const { channel, rate } = this.#read();
		const windowFrames = Math.round(rate * WINDOW_S);
		let longest = 0;
		let current = 0;
		for (let start = 0; start + windowFrames <= channel.length; start += windowFrames) {
			const window = channel.subarray(start, start + windowFrames);
			const amplitude = getAmplitude(window, frequency / rate);
			const energy = window.reduce((sum, sample) => sum + sample * sample, 0);
			const toneEnergy = amplitude * amplitude * windowFrames / 2;
			const isTone = energy > windowFrames * MIN_AMPLITUDE ** 2 / 2 && toneEnergy > MIN_PURITY * energy;
			current = isTone ? current + 1 : 0;
			longest = Math.max(longest, current);
		}
		return longest * WINDOW_S;
	}

	/** Waits for the next part of the sound and returns the amplitudes of its tones. */
	async measureNext(frequencies: number[], seconds: number) {
		const { channel: { length: start }, rate } = this.#read();
		const frames = Math.round(seconds * rate);
		const deadline = performance.now() + TIMEOUT_MS;
		for (;;) {
			const { channel } = this.#read();
			if (channel.length >= start + frames) {
				const window = channel.subarray(start, start + frames);
				return frequencies.map(frequency => getAmplitude(window, frequency / rate));
			}
			if (performance.now() > deadline)
				throw new Error("the phone plays nothing");
			await delay(POLL_MS);
		}
	}

	#getLength() {
		return Math.max(0, statSync(this.#path).size - HEADER_BYTES);
	}

	/** Returns the samples of the left channel. */
	#read() {
		/* QEMU writes the sizes into the header only at its exit. */
		const file = readFileSync(this.#path);
		const frameBytes = file.readUInt16LE(CHANNELS_OFFSET) * 2;
		const channel = new Int16Array(Math.floor((file.length - HEADER_BYTES) / frameBytes));
		for (let i = 0; i < channel.length; i++)
			channel[i] = file.readInt16LE(HEADER_BYTES + i * frameBytes);
		return { channel, rate: file.readUInt32LE(RATE_OFFSET) };
	}
}

function getPath(runPath: string) {
	return `${runPath}-sound.wav`;
}

/** The frequency is in cycles per sample. */
function getAmplitude(window: Int16Array, frequency: number) {
	let cosine = 0;
	let sine = 0;
	for (let i = 0; i < window.length; i++) {
		const phase = 2 * Math.PI * frequency * i;
		cosine += window[i]! * Math.cos(phase);
		sine += window[i]! * Math.sin(phase);
	}
	return 2 * Math.hypot(cosine, sine) / window.length;
}
