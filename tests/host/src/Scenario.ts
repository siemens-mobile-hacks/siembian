import type { Phone, PhoneOptions } from "./Phone.ts";

/** What a user does with the phone. An error ends the scenario. */
export interface Scenario {
	/** Creates the files of the phone, such as its memory card. Their paths start with runPath. */
	configure?(runPath: string): PhoneOptions;
	/** Starts with the phone switched off. */
	run(phone: Phone): Promise<void>;
}
