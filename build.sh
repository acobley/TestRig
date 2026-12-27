#!/bin/sh
#-----------------------------------------------------------------------------
# Build TestRig
#
#   ./build.sh                 configure + build Release, then open the app
#   ./build.sh --no-open       build only
#   ./build.sh --debug         Debug build
#   ./build.sh --xcode         generate build-xcode/TestRig.xcodeproj and open it
#   ./build.sh --test          build, run the analysis unit tests, then run the
#                              command-line tests against FaultySynth and
#                              FaultyFX (the deliberately broken instrument and
#                              effect): they must FAIL, and pass with the
#                              faults switched off
#   ./build.sh --clean         throw away build/ first
#
#   JUCE_DIR=/path/to/JUCE ./build.sh    use a JUCE checkout you already have,
#       e.g. JUCE_DIR=../SimpleDaw/build/_deps/juce-src (otherwise JUCE 8.0.10
#       is fetched once into build/_deps)
#-----------------------------------------------------------------------------
set -e
cd "$(dirname "$0")"

CONFIG=Release
OPEN=1
XCODE=0
TEST=0

while [ $# -gt 0 ]; do
	case "$1" in
		--debug)   CONFIG=Debug ;;
		--no-open) OPEN=0 ;;
		--xcode)   XCODE=1 ;;
		--clean)   rm -rf build build-xcode ;;
		--test)    TEST=1; OPEN=0 ;;
		*) echo "unknown option: $1"; exit 1 ;;
	esac
	shift
done

if ! command -v cmake >/dev/null 2>&1; then
	echo "error: cmake not found. Install it with:  brew install cmake"
	exit 1
fi
if [ "$(uname)" = "Darwin" ] && ! xcode-select -p >/dev/null 2>&1; then
	echo "error: no Xcode command-line tools. Install them with:  xcode-select --install"
	exit 1
fi

# A build folder made somewhere else (the project was moved) is refused by CMake
for d in build build-xcode; do
	if [ -f "$d/CMakeCache.txt" ]; then
		made_in=$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "$d/CMakeCache.txt")
		if [ -n "$made_in" ] && [ "$made_in" != "$(pwd)" ] && [ "$made_in" != "$(pwd -P)" ]; then
			echo "Note: $d/ was made for $made_in - starting it afresh"
			rm -rf "$d"
		fi
	fi
done

EXTRA=""
[ -n "$JUCE_DIR" ] && EXTRA="-DJUCE_DIR=$JUCE_DIR"

if [ "$XCODE" = 1 ]; then
	cmake -B build-xcode -G Xcode $EXTRA
	open build-xcode/TestRig.xcodeproj
	exit 0
fi

GEN="Unix Makefiles"
command -v ninja >/dev/null 2>&1 && GEN="Ninja"

# shellcheck disable=SC2086
cmake -B build -G "$GEN" -DCMAKE_BUILD_TYPE=$CONFIG $EXTRA
cmake --build build --config $CONFIG --parallel

if [ "$(uname)" = "Darwin" ]; then
	APP="build/TestRig_artefacts/$CONFIG/TestRig.app"
else
	APP="build/TestRig_artefacts/$CONFIG/TestRig"
fi
CLI="build/TestRigCli_artefacts/$CONFIG/TestRigCli"
FAULTY="build/FaultySynth_artefacts/$CONFIG/VST3/FaultySynth.vst3"
FAULTYFX="build/FaultyFX_artefacts/$CONFIG/VST3/FaultyFX.vst3"
SIDECHAIN="build/SidechainSynth_artefacts/$CONFIG/VST3/SidechainSynth.vst3"
echo
echo "Built: $APP"
echo "       $CLI"

if [ "$TEST" = 1 ]; then
	echo
	echo "== Analysis unit tests =="
	"build/TestRigAnalysisTests_artefacts/$CONFIG/TestRigAnalysisTests"

	echo
	echo "== FaultySynth: every test should FAIL =="
	set +e
	"$CLI" "$FAULTY" --step 6 --tail 8
	code=$?
	set -e
	if [ "$code" != 1 ]; then echo "expected FAIL (exit 1), got exit $code"; exit 1; fi

	echo
	echo "== FaultySynth with its faults switched off: denormals should PASS =="
	out=$("$CLI" "$FAULTY" --only denormals --tail 8 --set "Denormal trap=0")
	echo "$out" | grep -E "^Denormals \[PASS\]"

	echo
	echo "== The report says which OS and type of machine it ran on =="
	echo "$out" | grep -E "^Tested on macOS [0-9.]+; .*[0-9]+ cores?; [0-9]+ GB memory; TestRig running as "

	echo
	echo "== FaultySynth's state chunk leaves out \"Not saved\": TestRig should note it (without failing),"
	echo "   test with the settings given, and leave them as they were =="
	out=$("$CLI" "$FAULTY" --only denormals --tail 8 --set "Denormal trap=0" --set "Not saved=1")
	echo "$out" | grep -E "^OVERALL: PASS"
	echo "$out" | grep -F "didn't bring back: Not saved (High -> Low). TestRig set it back"
	echo "$out" | grep -E "^After the run: Denormal trap = Off"
	echo "$out" | grep -E "^After the run: Not saved = High"
	echo "$out" | grep -E "^    Not saved = High  \(default Low\)"

	echo
	echo "== FaultySynth's \"Meter\" is read-only and moves on every block: TestRig must leave it out of"
	echo "   the round-trip check (as a DAW, which never saves it), and not count it as a setting =="
	echo "$out" | grep -E "^    1 read-only \(live\).*: Meter$"
	if echo "$out" | grep -F "didn't bring back" | grep -F "Meter"; then echo "the read-only Meter was reported as not restored"; exit 1; fi

	echo
	echo "== FaultyFX: every test should FAIL =="
	set +e
	"$CLI" "$FAULTYFX" --step 6 --tail 8
	code=$?
	set -e
	if [ "$code" != 1 ]; then echo "expected FAIL (exit 1), got exit $code"; exit 1; fi

	echo
	echo "== FaultyFX with its faults switched off: aliasing and denormals should PASS =="
	echo "   (the NaN test always tries Resonance at maximum, so it can't be switched off)"
	"$CLI" "$FAULTYFX" --only aliasing,denormals --step 6 --tail 8 --set "Drive=0" --set "Denormal trap=0" | grep -E "^OVERALL: PASS"

	echo
	echo "== FaultyFX frequency response: the latency lie should WARN =="
	"$CLI" "$FAULTYFX" --only response --set "Drive=0" --set "Denormal trap=0" | grep -E "^Response  \[WARN\]"

	echo
	echo "== FaultyFX honest, Tone at 0.5 (a 632 Hz low-pass): should PASS =="
	"$CLI" "$FAULTYFX" --only response --set "Drive=0" --set "Denormal trap=0" --set "Latency lie=0" --set "Tone=0.5" | grep -E "^Response  \[PASS\]"
	echo
	echo "== FaultyFX distortion: Drive's clipper reads heavy odd-harmonic THD, reported as INFO, not a fail =="
	out=$("$CLI" "$FAULTYFX" --only distortion --rates 44100)
	echo "$out" | grep -E "^Distortion \[INFO\]  THD [0-9]{2}\.[0-9] %"
	echo "$out" | grep -F "odd-dominant"
	echo "$out" | grep -E "^OVERALL: INFO"

	echo
	echo "== FaultyFX with Drive off: a clean path reads THD below -120 dB =="
	"$CLI" "$FAULTYFX" --only distortion --rates 44100 --set "Drive=0" | grep -E "^Distortion \[INFO\]  THD .* \(-1[2-9][0-9]\.[0-9] dB\)"

	echo
	echo "== SidechainSynth as an effect: the tests go into its side-chain, a note held; its low-pass is measured =="
	out=$("$CLI" "$SIDECHAIN" --as-effect --only response --rates 44100)
	echo "$out" | grep -E "^Ext input \[PASS\]  Instrument tested as an effect through its \"Sidechain\" input"
	echo "$out" | grep -E "^Response  \[PASS\].*a high cut at"

	echo
	echo "== SidechainSynth with its input turned off: TestRig must say the input isn't reaching the output =="
	set +e
	out=$("$CLI" "$SIDECHAIN" --as-effect --only response --rates 44100 --set "Input level=0")
	code=$?
	set -e
	if [ "$code" != 2 ]; then echo "expected couldn't-run (exit 2), got exit $code"; exit 1; fi
	echo "$out" | grep -E "^ERROR: The external input isn't reaching the output"

	echo
	echo "== SidechainSynth with no note held: its amp stays shut, and TestRig says so =="
	set +e
	out=$("$CLI" "$SIDECHAIN" --as-effect --no-gate --only response --rates 44100)
	code=$?
	set -e
	if [ "$code" != 2 ]; then echo "expected couldn't-run (exit 2), got exit $code"; exit 1; fi
	echo "$out" | grep -E "No note was held"

	echo
	echo "== SidechainSynth with its own oscillator up: TestRig warns that it adds sound of its own =="
	"$CLI" "$SIDECHAIN" --as-effect --only response --rates 44100 --set "Osc level=0.5" | grep -E "^Ext input \[WARN\]"

	echo
	echo "== SidechainSynth: every test through the side-chain =="
	"$CLI" "$SIDECHAIN" --as-effect --step 6 --tail 8 | grep -E "^OVERALL: PASS"

	echo
	echo "== --list tags it [ext in] =="
	"$CLI" --list --path "$(dirname "$SIDECHAIN")" | grep -E "^VST3 instrument  SidechainSynth .*\[ext in: \"Sidechain\"\]"

	echo
	echo "All good."
fi

if [ "$OPEN" = 1 ] && [ "$(uname)" = "Darwin" ]; then
	open "$APP"
fi
