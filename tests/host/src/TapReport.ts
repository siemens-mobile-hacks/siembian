/** Follows the plan and the top-level results of a TAP stream. The indented subtests belong to their test. */
export class TapReport {
	#plan: number | undefined;
	#finished = 0;
	#failed: string[] = [];
	#current = "";
	#abortReason: string | undefined;

	addLine(line: string) {
		const plan = /^1\.\.(\d+)$/.exec(line)?.[1];
		if (plan !== undefined && this.#plan !== undefined) {
			this.#abortReason = `the phone restarted during ${this.#current}`;
		} else if (plan !== undefined) {
			this.#plan = Number(plan);
		}
		if (line.startsWith("Bail out!") || line.startsWith("FAULT: "))
			this.#abortReason = line;
		this.#current = /^# Subtest: (.*)$/.exec(line)?.[1] ?? this.#current;

		const result = /^(not )?ok \d+ - (.*)$/.exec(line);
		if (result) {
			this.#finished++;
			if (result[1])
				this.#failed.push(result[2] ?? "");
		}
	}

	/** A failure that only the host sees, such as a wrong interval. */
	addHostProblem(problem: string) {
		this.#failed.push(`${this.#current} (${problem})`);
	}

	/** The tests gave up, or a second plan showed that the phone crashed and the image started again. */
	get isAborted() {
		return this.#abortReason !== undefined;
	}

	get remaining() {
		return this.#plan === undefined ? undefined : this.#plan - this.#finished;
	}

	get nextNumber() {
		return this.#finished + 1;
	}

	get failure() {
		if (this.#abortReason !== undefined)
			return this.#abortReason;
		if (this.#plan === undefined)
			return "no test plan received";
		if (this.#failed.length)
			return `failed: ${this.#failed.join(", ")}`;
		if (this.#finished != this.#plan)
			return `${this.#finished} of ${this.#plan} tests finished`;
		return undefined;
	}
}
