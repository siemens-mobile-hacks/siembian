# MIDP MIDI playback probe

Build with a CLDC 1.1 and MIDP 2.0 API tree that includes MMAPI, Eclipse
ECJ with Java 1.3 source support and ProGuard with microedition support.
Use API stubs that declare InterruptedException on Thread.join().

~~~sh
MIDP_API=/path/to/classes ECJ=/path/to/ecj.jar PROGUARD=/path/to/proguard.jar \
    baseport/siemens/dsp/test/midp/build.sh
~~~

Copy build/midp/SiemensMidi.jar to a FAT16 card as MIDI.JAR. Use the
RM-170 v07.36 hybrid on the QEMU-only siemens-el71_32m configuration.
The 16 MiB phone configuration can install the package but may run
out of memory before the JVM starts. Never flash the 32 MiB configuration
to a phone.

Open Office, File manager, the memory card and MIDI.JAR. Install on
the card, then start Siemens MIDI under Installations. Select Replay
after the result, then Exit. Record the speaker at 48 kHz. For both
plays expect A4 (440 Hz) and C5 (523 Hz) together for about 900 ms,
then C5 alone for about 600 ms, then silence. C5 must remain audible
while channel 0 is muted. Verify that Exit returns to Installations.
The built-in speaker sums the two panned inputs. The form checks
that the second channel retains its original positive volume and checks
program readback only when the VM advertises bank queries. The capture
checks the audible result.

During a third play, select Exit while both notes sound. Verify that
Installations returns without a lingering note. For a pause/resume check,
suspend the MIDlet during playback and resume immediately. A single
fresh playback should start after the previous player has closed.
