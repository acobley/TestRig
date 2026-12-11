#!/bin/bash
#-----------------------------------------------------------------------------
# Build a distributable .pkg installer for TestRig.
#
# Build the app first (a clean Release build is best for a release):
#
#   JUCE_DIR=../SimpleDaw/build/_deps/juce-src ./build.sh --no-open --clean --test
#   installer/build-installer.sh
#
# The result is installer/TestRig-<version>.pkg, which installs
#
#   /Applications/TestRig.app          (required)
#   /usr/local/bin/TestRigCli          (optional, selected by default)
#
# FaultySynth and FaultyFX are test fixtures and are never packaged.
#
# SIGNING
#
#   With no arguments the app and tool are ad-hoc signed and the .pkg is not
#   signed: fine on this Mac, refused by Gatekeeper once downloaded.
#   For distribution, the same two certificates and notary profile as the
#   plug-in installers (one profile notarises anything from the team):
#
#     installer/build-installer.sh \
#       --sign-app       "Developer ID Application: Your Name (TEAMID)" \
#       --sign-installer "Developer ID Installer: Your Name (TEAMID)" \
#       --notarize       my-notary-profile
#
#   --list-identities shows what this Mac has; a SHA-1 hash works too.
#
# WHAT IS DIFFERENT FROM A PLUG-IN INSTALLER
#
#   TestRig is a plug-in HOST. Signed with the hardened runtime (which
#   notarisation requires) an app may only load code signed by its own team,
#   so every third-party VST3/AU would fail to load. TestRig.entitlements
#   turns that off (disable-library-validation) and allows JIT / unsigned
#   executable memory, which some plug-ins use. The CLI gets the same.
#-----------------------------------------------------------------------------
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"

NAME="TestRig"
APP_PKG_ID="com.aecobley.testrig.app.pkg"
CLI_PKG_ID="com.aecobley.testrig.cli.pkg"
ENTITLEMENTS="$HERE/TestRig.entitlements"

# The version comes out of CMakeLists.txt, not out of a second copy here.
VERSION="$(sed -n 's/^set(APP_VERSION[[:space:]]*"\([^"]*\)").*/\1/p' "$ROOT/CMakeLists.txt")"
if [ -z "$VERSION" ]; then
    echo "build-installer: could not read APP_VERSION out of CMakeLists.txt" >&2
    exit 1
fi

SIGN_APP="-"          # ad-hoc
SIGN_INSTALLER=""
NOTARY_PROFILE=""
CONFIG="Release"

while [ $# -gt 0 ]; do
    case "$1" in
        --sign-app)       SIGN_APP="$2"; shift 2 ;;
        --sign-installer) SIGN_INSTALLER="$2"; shift 2 ;;
        --notarize)       NOTARY_PROFILE="$2"; shift 2 ;;
        --config)         CONFIG="$2"; shift 2 ;;
        --list-identities)
            echo "Code-signing identities (for --sign-app):"
            security find-identity -v -p codesigning || true
            echo
            echo "Installer identities (for --sign-installer; not code-signing certificates,"
            echo "so they are not in the list above):"
            security find-identity -v | grep "Developer ID Installer" || echo "  none"
            exit 0 ;;
        -h|--help)        sed -n '2,38p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) echo "build-installer: unknown argument '$1'" >&2; exit 1 ;;
    esac
done

[ "$(uname -s)" = "Darwin" ] || { echo "build-installer: this needs macOS." >&2; exit 1; }
for tool in pkgbuild productbuild codesign; do
    command -v "$tool" >/dev/null 2>&1 || {
        echo "build-installer: $tool not found. Install the Xcode command line tools." >&2
        exit 1
    }
done

#-----------------------------------------------------------------------------
# Refuse --notarize up front without both real identities: Apple notarises
# the package AND what's inside it, so an ad-hoc payload or an unsigned
# package is rejected - after a long wait.
#-----------------------------------------------------------------------------
if [ -n "$NOTARY_PROFILE" ]; then
    [ -n "$SIGN_INSTALLER" ] || { echo "build-installer: --notarize needs --sign-installer." >&2; exit 1; }
    [ "$SIGN_APP" != "-" ]   || { echo "build-installer: --notarize needs --sign-app with a Developer ID Application identity; an ad-hoc payload is rejected." >&2; exit 1; }
fi

#-----------------------------------------------------------------------------
# The identities must exist, checked before anything is staged. codesign
# matches the name as a literal substring, so a doubled space (usually after
# "Application:", from a copy and paste) reads exactly like a missing
# certificate. Named here when that's what it is. A SHA-1 hash is accepted.
#-----------------------------------------------------------------------------
check_identity () {
    label="$1"; wanted="$2"; available="$3"
    if printf '%s' "$wanted" | grep -Eq '^[0-9A-Fa-f]{40}$'; then return 0; fi
    if printf '%s\n' "$available" | grep -Fq "$wanted"; then return 0; fi

    echo "build-installer: no $label identity matches" >&2
    echo "    $wanted" >&2
    squashed="$(printf '%s' "$wanted" | tr -s ' ')"
    if printf '%s\n' "$available" | tr -s ' ' | grep -Fq "$squashed"; then
        echo "It matches once runs of spaces are collapsed: the certificate is there and" >&2
        echo "the string has a doubled space. Use this, or the SHA-1 hash:" >&2
        echo "    $squashed" >&2
    else
        echo "Available:" >&2
        printf '%s\n' "$available" | sed 's/^/    /' >&2
    fi
    exit 1
}

[ "$SIGN_APP" = "-" ] || check_identity "--sign-app" "$SIGN_APP" "$(security find-identity -v -p codesigning 2>/dev/null)"
[ -z "$SIGN_INSTALLER" ] || check_identity "--sign-installer" "$SIGN_INSTALLER" "$(security find-identity -v 2>/dev/null | grep "Developer ID Installer")"

APP_SRC="$ROOT/build/${NAME}_artefacts/$CONFIG/$NAME.app"
CLI_SRC="$ROOT/build/${NAME}Cli_artefacts/$CONFIG/${NAME}Cli"
for f in "$APP_SRC" "$CLI_SRC"; do
    [ -e "$f" ] || {
        echo "build-installer: $f is not there. Build first:" >&2
        echo "  JUCE_DIR=../SimpleDaw/build/_deps/juce-src ./build.sh --no-open --clean --test" >&2
        exit 1
    }
done

WORK="$HERE/build"
rm -rf "$WORK"
mkdir -p "$WORK/root-app" "$WORK/root-cli" "$WORK/pkgs" "$WORK/resources"

echo "==> $NAME $VERSION, from $CONFIG"

# Stage copies: the build tree is left as it was
ditto "$APP_SRC" "$WORK/root-app/$NAME.app"
cp "$CLI_SRC" "$WORK/root-cli/${NAME}Cli"

# Both binaries should be universal; say so if not
for bin in "$WORK/root-app/$NAME.app/Contents/MacOS/$NAME" "$WORK/root-cli/${NAME}Cli"; do
    archs="$(lipo -archs "$bin")"
    echo "==> $(basename "$bin"): $archs"
    case "$archs" in *arm64*x86_64*|*x86_64*arm64*) ;; *) echo "    (not universal)";; esac
done

# No absolute symlinks: they would point at this machine
links="$(find "$WORK/root-app" "$WORK/root-cli" -type l -lname '/*' || true)"
[ -z "$links" ] || { echo "build-installer: absolute symlinks in the payload:" >&2; echo "$links" >&2; exit 1; }

#-----------------------------------------------------------------------------
# SIGN, INSIDE OUT: nested code first, then the app that seals it. Developer
# ID needs a secure timestamp and the hardened runtime (notarisation insists
# on both); ad-hoc can't carry a timestamp, so --timestamp=none there.
#-----------------------------------------------------------------------------
if [ "$SIGN_APP" = "-" ]; then
    CODESIGN_FLAGS=(--force --timestamp=none --options runtime --entitlements "$ENTITLEMENTS")
    echo "==> signing ad-hoc (local use only - cannot be notarised)"
else
    CODESIGN_FLAGS=(--force --timestamp --options runtime --entitlements "$ENTITLEMENTS")
    echo "==> signing as: $SIGN_APP (hardened runtime, secure timestamp, TestRig.entitlements)"
fi

APP="$WORK/root-app/$NAME.app"
# nested bundles and libraries, deepest first
while IFS= read -r nested; do
    [ -n "$nested" ] || continue
    echo "    nested: ${nested#$APP/}"
    codesign "${CODESIGN_FLAGS[@]}" --sign "$SIGN_APP" "$nested"
done < <(find "$APP/Contents" \( -name '*.framework' -o -name '*.dylib' -o -name '*.bundle' -o -name '*.appex' -o -name '*.xpc' \) -prune -print \
         | awk '{ print length, $0 }' | sort -rn | cut -d' ' -f2-)

codesign "${CODESIGN_FLAGS[@]}" --sign "$SIGN_APP" "$APP"
codesign "${CODESIGN_FLAGS[@]}" --sign "$SIGN_APP" --identifier "com.aecobley.testrigcli" "$WORK/root-cli/${NAME}Cli"

codesign --verify --deep --strict "$APP"
codesign --verify --strict "$WORK/root-cli/${NAME}Cli"
echo "==> signatures verify"

#-----------------------------------------------------------------------------
# COMPONENT PACKAGES. app-component.plist makes the app NOT relocatable:
# otherwise Installer would "upgrade" any TestRig.app it can find with this
# bundle id (such as build/'s) in place, and nothing would land in
# /Applications.
#-----------------------------------------------------------------------------
pkgbuild --quiet \
    --root "$WORK/root-app" \
    --component-plist "$HERE/app-component.plist" \
    --identifier "$APP_PKG_ID" \
    --version "$VERSION" \
    --install-location "/Applications" \
    "$WORK/pkgs/$NAME-App.pkg"

pkgbuild --quiet \
    --root "$WORK/root-cli" \
    --identifier "$CLI_PKG_ID" \
    --version "$VERSION" \
    --install-location "/usr/local/bin" \
    "$WORK/pkgs/$NAME-CLI.pkg"
echo "==> component packages built"

#-----------------------------------------------------------------------------
# THE PRODUCT ARCHIVE
#-----------------------------------------------------------------------------
for f in welcome.html conclusion.html; do
    sed "s/__VERSION__/$VERSION/g" "$HERE/resources/$f" > "$WORK/resources/$f"
done
sed "s/__VERSION__/$VERSION/g" "$HERE/distribution.xml" > "$WORK/distribution.xml"

if command -v xmllint >/dev/null 2>&1; then
    xmllint --noout "$WORK/distribution.xml" || { echo "build-installer: distribution.xml is not well-formed." >&2; exit 1; }
fi

UNSIGNED="$WORK/$NAME-$VERSION-unsigned.pkg"
FINAL="$HERE/$NAME-$VERSION.pkg"
rm -f "$FINAL"

productbuild \
    --distribution "$WORK/distribution.xml" \
    --package-path "$WORK/pkgs" \
    --resources "$WORK/resources" \
    "$UNSIGNED"

#-----------------------------------------------------------------------------
# Validate the Distribution INSIDE the archive - the one the installing Mac
# reads. A bad one shows there only as "pagecontroller error -1". Every
# pkg-ref must resolve; flattened first because pkg-ref elements span lines,
# and finding none is a failure, not a pass.
#-----------------------------------------------------------------------------
rm -rf "$WORK/expanded"
pkgutil --expand "$UNSIGNED" "$WORK/expanded"
[ -f "$WORK/expanded/Distribution" ] || { echo "build-installer: no Distribution in the archive." >&2; exit 1; }
if command -v xmllint >/dev/null 2>&1; then
    xmllint --noout "$WORK/expanded/Distribution" || { echo "build-installer: the shipped Distribution is not well-formed." >&2; exit 1; }
fi
refs=$(tr '\n' ' ' < "$WORK/expanded/Distribution" \
       | grep -o '<pkg-ref[^>]*>[^<]*\.pkg</pkg-ref>' \
       | sed 's/.*>\([^<>]*\.pkg\)<.*/\1/' || true)
[ -n "$refs" ] || { echo "build-installer: found no pkg-ref in the shipped Distribution." >&2; exit 1; }
missing=""
for ref in $refs; do
    ref="${ref#\#}"
    [ -e "$WORK/expanded/$ref" ] || missing="$missing $ref"
done
[ -z "$missing" ] || { echo "build-installer: the Distribution names packages not in the archive:$missing" >&2; exit 1; }
echo "==> the shipped Distribution is well-formed and every pkg-ref resolves ($(echo $refs))"

if [ -n "$SIGN_INSTALLER" ]; then
    echo "==> signing the installer as: $SIGN_INSTALLER"
    productsign --sign "$SIGN_INSTALLER" "$UNSIGNED" "$FINAL"
    pkgutil --check-signature "$FINAL"
else
    cp "$UNSIGNED" "$FINAL"
    echo "==> NOT SIGNED: fine locally, refused by Gatekeeper once downloaded."
fi

if [ -n "$NOTARY_PROFILE" ]; then
    echo "==> submitting for notarisation (this waits, and can take minutes)"
    out="$(xcrun notarytool submit "$FINAL" --keychain-profile "$NOTARY_PROFILE" --wait 2>&1)" || true
    echo "$out"
    if ! printf '%s' "$out" | grep -q "status: Accepted"; then
        id="$(printf '%s' "$out" | sed -n 's/^ *id: \([0-9a-f-]*\).*/\1/p' | head -1)"
        echo "build-installer: notarisation was not accepted." >&2
        [ -n "$id" ] && xcrun notarytool log "$id" --keychain-profile "$NOTARY_PROFILE" >&2 || true
        exit 1
    fi
    xcrun stapler staple "$FINAL"
    xcrun stapler validate "$FINAL"
    echo "==> notarised and stapled"

    # The real test: ask Gatekeeper what it will say on a Mac that downloads it
    assessment="$(spctl --assess --type install -vv "$FINAL" 2>&1 || true)"
    echo "$assessment"
    printf '%s' "$assessment" | grep -q "source=Notarized Developer ID" || {
        echo "build-installer: Gatekeeper did NOT accept the package. Do not ship it." >&2
        exit 1
    }
    echo "==> Gatekeeper accepts it as a notarised Developer ID package"
fi

# Record which commit this came from
if git -C "$ROOT" rev-parse --git-dir >/dev/null 2>&1; then
    {
        echo "commit=$(git -C "$ROOT" rev-parse HEAD)"
        echo "version=$VERSION"
        [ -n "$(git -C "$ROOT" status --porcelain 2>/dev/null)" ] && echo "dirty=yes" || echo "dirty=no"
    } > "$HERE/.built-from"
fi

# Keep the staged, signed app and tool for testing; drop the rest
rm -rf "$WORK/expanded" "$WORK/pkgs" "$UNSIGNED"

echo
echo "    $FINAL"
echo "    SHA-256 $(shasum -a 256 "$FINAL" | cut -d' ' -f1)"
echo
echo "    Installs:  /Applications/$NAME.app"
echo "               /usr/local/bin/${NAME}Cli (optional)"
echo "    Signed copies for testing: $WORK/root-app, $WORK/root-cli"
