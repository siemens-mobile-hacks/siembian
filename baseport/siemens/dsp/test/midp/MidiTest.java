import java.io.ByteArrayInputStream;
import javax.microedition.lcdui.Command;
import javax.microedition.lcdui.CommandListener;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Displayable;
import javax.microedition.lcdui.Form;
import javax.microedition.media.Manager;
import javax.microedition.media.Player;
import javax.microedition.media.control.MIDIControl;
import javax.microedition.midlet.MIDlet;

public final class MidiTest extends MIDlet implements CommandListener, Runnable {
	private static final byte[] SONG = {
		'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 100,
		'M', 'T', 'r', 'k', 0, 0, 0, 5, (byte) 0x87, 0x68, (byte) 0xff, 0x2f, 0
	};

	private final Form form = new Form("Siemens MIDI");
	private final Command replay = new Command("Replay", Command.OK, 1);
	private final Command exit = new Command("Exit", Command.EXIT, 2);
	private Thread worker;
	private boolean destroyed;

	public MidiTest() {
		form.addCommand(exit);
		form.addCommand(replay);
		form.setCommandListener(this);
	}

	public synchronized void startApp() {
		if (destroyed)
			return;
		Display.getDisplay(this).setCurrent(form);
		if (worker == null || !worker.isAlive()) {
			form.deleteAll();
			worker = new Thread(this);
			worker.start();
		}
	}

	public synchronized void pauseApp() {
		if (worker == null)
			return;
		worker.interrupt();
		while (worker.isAlive()) {
			try {
				worker.join();
			} catch (InterruptedException interrupted) {
				continue;
			}
		}
	}

	public synchronized void destroyApp(boolean unconditional) {
		destroyed = true;
		pauseApp();
	}

	public void commandAction(Command command, Displayable screen) {
		if (command == replay) {
			startApp();
		} else if (command == exit) {
			destroyApp(true);
			notifyDestroyed();
		}
	}

	public void run() {
		Player player = null;
		try {
			player = Manager.createPlayer(new ByteArrayInputStream(SONG), "audio/midi");
			player.prefetch();
			MIDIControl midi = (MIDIControl) player.getControl("MIDIControl");
			if (midi == null)
				throw new Exception("Missing MIDIControl");
			player.start();
			Thread.sleep(500);
			midi.setProgram(0, 0, 73);
			midi.setProgram(1, 0, 73);
			midi.shortMidiEvent(0xb0, 10, 0);
			midi.shortMidiEvent(0xb1, 10, 127);
			midi.setChannelVolume(0, 127);
			Thread.sleep(100);
			if (midi.isBankQuerySupported()) {
				int[] program = midi.getProgram(0);
				if (program[1] != 73)
					throw new Exception("Program mismatch");
			}
			int level = midi.getChannelVolume(0);
			form.append("Channel 0 volume " + level + "\n");
			if (level != 127)
				throw new Exception("Volume mismatch");
			int peerLevel = midi.getChannelVolume(1);
			if (peerLevel <= 0 || peerLevel > 127)
				throw new Exception("Invalid channel 1 volume");
			midi.shortMidiEvent(0x90, 69, 110);
			midi.shortMidiEvent(0x91, 72, 110);
			Thread.sleep(900);
			midi.setChannelVolume(0, 0);
			Thread.sleep(600);
			if (midi.getChannelVolume(0) != 0 || midi.getChannelVolume(1) != peerLevel)
				throw new Exception("Channel isolation failed");
			midi.shortMidiEvent(0x81, 72, 0);
			midi.shortMidiEvent(0x80, 69, 0);
			Thread.sleep(400);
			form.append("MIDI calls passed. Expect A4 and C5, then C5 alone.");
		} catch (InterruptedException stopped) {
			form.append("Stopped");
		} catch (Exception error) {
			form.append("Failed " + error.toString());
		} finally {
			if (player != null)
				player.close();
		}
	}
}
