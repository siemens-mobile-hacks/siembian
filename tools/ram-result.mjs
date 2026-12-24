export async function captureRamResult(port, signal, output) {
	let transcript = "";
	while (!signal.aborted) {
		const data = await port.readNextChunk(signal);
		if (!data)
			break;
		output.write(data);
		transcript += data.toString("latin1");
	}

	const lines = transcript.replaceAll("\0", "").split(/\r?\n/);
	for (const marker of ["TextShell RAM drive check", "TextShell L2 reuse check"]) {
		const results = lines.filter(line => line.startsWith(marker));
		if (!results.length)
			throw new Error("Missing UART result: " + marker);
		if (results.length !== 1 || results[0] !== marker + " 0")
			throw new Error("Unexpected UART result: " + results.join(", "));
	}
	const failure = lines.find(line => line.startsWith("RAM power off returned"));
	if (failure)
		throw new Error(failure);
}
