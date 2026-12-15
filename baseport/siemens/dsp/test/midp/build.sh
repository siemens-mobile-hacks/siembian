#!/bin/sh
set -eu
cd "$(dirname "$0")"
: "${MIDP_API:?Set MIDP_API to the CLDC 1.1 and MIDP 2.0 classes with MMAPI}"
: "${ECJ:?Set ECJ to the Eclipse compiler jar with Java 1.3 support}"
: "${PROGUARD:?Set PROGUARD to the ProGuard jar with microedition support}"
out=../../../../../build/midp
mkdir -p "$out/classes"
java -jar "$ECJ" -source 1.3 -target 1.1 -bootclasspath "$MIDP_API" -d "$out/classes" MidiTest.java
java -jar "$PROGUARD" -microedition -dontshrink -dontoptimize -dontobfuscate \
	-libraryjars "$MIDP_API" -injars "$out/classes" -outjars "$out/verified.jar"
cp "$out/verified.jar" "$out/SiemensMidi.jar"
jar ufm "$out/SiemensMidi.jar" manifest.mf
