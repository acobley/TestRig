#!/bin/bash
#------------------------------------------------------------------------
# installer/publish-release.sh
#
# Publish a built, signed, notarised, stapled TestRig .pkg as a GitHub
# Release, then start the GitHub Actions build of the Windows installer
# (setup.exe) from the same tag and attach it to the same release. Modelled on the plug-in
# projects' publish-release.sh.
#
# It does NOT build or sign anything - build-installer.sh does that, once -
# and it refuses to publish anything it is not happy with.
#
#     installer/publish-release.sh [--dry-run] [--no-windows] [--commit <sha>] [--remote <name>]
#
#   --dry-run     check everything, then print every command that would change
#                 anything (push, tag, release, Windows build) without running it
#   --no-windows  publish the Mac .pkg only; don't start the Windows build
#   --commit      the commit to tag (see "WHICH COMMIT" below)
#   --remote      push somewhere other than origin (or REMOTE=)
#
# THE WINDOWS INSTALLER
#
#   After the release is created, this runs the windows-release.yml workflow
#   on the tag (gh workflow run), waits for it (gh run watch) and prints the
#   URLs of the setup.exe and the portable zip. The workflow builds the TAGGED commit, so that commit must
#   contain .github/workflows/windows-release.yml: this refuses to start if it
#   doesn't (a release from before the Windows build existed: --no-windows).
#   If the Windows build fails, the Mac release is already published; fix it
#   and re-run the workflow - see the message it prints.
#
# WHAT IT REFUSES, and why:
#
#   * a missing or unauthenticated `gh` - checked FIRST, so a push and a
#     tag never happen without the release that should follow them;
#   * a package that is not signed by a Developer ID Installer, not
#     stapled, or not accepted by Gatekeeper as Notarized Developer ID;
#   * release notes whose SHA-256 is not this package's (stapling changes
#     the bytes, so a hash taken before it is wrong) or still a placeholder;
#   * uncommitted changes: the tag would not describe the tree;
#   * a tagged commit without the Windows release workflow (unless
#     --no-windows), since the installer must come from the same source;
#   * a tag v<version> that already exists, here or on GitHub, at another
#     commit, or a GitHub release that already exists. A published tag is
#     never moved: bump the version instead.
#
# WHICH COMMIT
#
#   build-installer.sh records the commit it built from in .built-from. If
#   that build was clean, that commit is tagged. If it was built with
#   uncommitted changes (typically the version bump, committed afterwards),
#   the default is the commit that set APP_VERSION to this version, which
#   must contain the recorded commit. --commit <sha> overrides either.
#------------------------------------------------------------------------
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
DRY_RUN=0
WINDOWS=1
WIN_WORKFLOW="windows-release.yml"
COMMIT=""
REMOTE="${REMOTE:-origin}"
while [ $# -gt 0 ]; do
    case "$1" in
        --dry-run) DRY_RUN=1; shift ;;
        --no-windows) WINDOWS=0; shift ;;
        --commit)  COMMIT="$2"; shift 2 ;;
        --remote)  REMOTE="$2"; shift 2 ;;
        -h|--help) sed -n '2,50p' "$0"; exit 0 ;;
        *) echo "publish-release: unknown argument '$1'" >&2; exit 1 ;;
    esac
done

die () { echo "publish-release: $*" >&2; exit 1; }
say () { echo "==> $*"; }
# Anything that changes something outside this checkout goes through here
run () {
    if [ "$DRY_RUN" = 1 ]; then
        printf '    [dry run] would run:'; printf ' %q' "$@"; echo
    else
        "$@"
    fi
}

[ "$(uname -s)" = "Darwin" ] || die "this needs macOS - stapler and spctl are Apple's."

#--- gh first: nothing is pushed unless the release can follow it --------
command -v gh >/dev/null || die "gh is not installed - see cli.github.com"
gh auth status >/dev/null 2>&1 || die "gh is not authenticated - run: gh auth login"
say "gh is installed and authenticated"

VERSION="$(sed -n 's/^set(APP_VERSION[[:space:]]*"\([^"]*\)").*/\1/p' "$ROOT/CMakeLists.txt")"
[ -n "$VERSION" ] || die "could not read APP_VERSION out of CMakeLists.txt"
NAME="$(sed -n 's/^NAME="\([^"]*\)".*/\1/p' "$HERE/build-installer.sh" | head -1)"
[ -n "$NAME" ] || die "could not read NAME out of build-installer.sh"

PKG="$HERE/$NAME-$VERSION.pkg"
NOTES="$HERE/release-notes-$VERSION.md"
TAG="v$VERSION"
REL_PKG="installer/$NAME-$VERSION.pkg"
REL_NOTES="installer/release-notes-$VERSION.md"
say "$NAME $VERSION: $REL_PKG"

[ -f "$PKG" ]   || die "no package at $PKG - run build-installer.sh with --notarize first."
[ -f "$NOTES" ] || die "no release notes at $NOTES."

repo="$(git -C "$ROOT" remote get-url "$REMOTE" 2>/dev/null | sed 's#.*github.com[:/]##; s#\.git$##')"
[ -n "$repo" ] || die "no remote called $REMOTE."

#--- a clean tree --------------------------------------------------------
dirty="$(git -C "$ROOT" status --porcelain)"
[ -z "$dirty" ] || die "there are uncommitted changes:
$dirty
Commit them first: the tag must describe the tree."

#--- signed, stapled, and Gatekeeper says yes ----------------------------
say "checking the package's signature"
sig="$(pkgutil --check-signature "$PKG" 2>&1 || true)"
printf '%s\n' "$sig" | sed -n '2,4p' | sed 's/^ */    /'
printf '%s' "$sig" | grep -q "Developer ID Installer" || die "$PKG is not signed with a Developer ID Installer certificate."

say "checking the package is stapled"
xcrun stapler validate "$PKG" >/dev/null 2>&1 || die \
    "$PKG is NOT stapled. Without the ticket it is accepted only while the
downloading Mac can reach Apple. Rebuild with --notarize."

say "asking Gatekeeper the question the downloading Mac will ask"
assessment="$(spctl --assess --type install -vv "$PKG" 2>&1 || true)"
printf '%s\n' "$assessment" | sed 's/^/    /'
printf '%s' "$assessment" | grep -q "source=Notarized Developer ID" || die \
    "Gatekeeper did not accept this package as Notarized Developer ID. Do not publish it."

#--- the checksum in the notes is this package's -------------------------
sha="$(shasum -a 256 "$PKG" | awk '{print $1}')"
say "SHA-256 of the stapled package: $sha"
grep -q "__SHA256__\|<paste" "$NOTES" && die "the notes still hold a SHA-256 placeholder: put $sha in $REL_NOTES."
grep -q "$sha" "$NOTES" || die "the notes do not carry this package's SHA-256 ($sha).
Either the package was rebuilt after the notes were written, or the notes
describe a different build. Check before publishing."
say "the notes carry this checksum"

#--- which commit ---------------------------------------------------------
built_commit="" built_version="" built_dirty=""
if [ -f "$HERE/.built-from" ]; then
    built_commit="$(sed -n 's/^commit=//p' "$HERE/.built-from")"
    built_version="$(sed -n 's/^version=//p' "$HERE/.built-from")"
    built_dirty="$(sed -n 's/^dirty=//p' "$HERE/.built-from")"
    [ "$built_version" = "$VERSION" ] || die \
        "the package is $VERSION but .built-from records $built_version: rebuild."
fi

if [ -n "$COMMIT" ]; then
    TAG_COMMIT="$(git -C "$ROOT" rev-parse --verify "$COMMIT^{commit}" 2>/dev/null)" || die "--commit $COMMIT is not a commit here."
    say "tagging $TAG_COMMIT, as given by --commit"
elif [ -n "$built_commit" ] && [ "$built_dirty" = "no" ]; then
    TAG_COMMIT="$built_commit"
    say "the package was built from a clean tree at $TAG_COMMIT"
else
    # the commit that put this version into CMakeLists.txt (the oldest that
    # added the line), not the latest: later commits are not in this package
    version_re="set\\(APP_VERSION[[:space:]]+\"${VERSION//./\\.}\"\\)"
    TAG_COMMIT="$(git -C "$ROOT" log --reverse --format=%H -G "$version_re" -- CMakeLists.txt | head -1)"
    [ -n "$TAG_COMMIT" ] || die "no commit sets APP_VERSION to $VERSION: commit the version bump, or pass --commit <sha>."
    say "the package was built with uncommitted changes${built_commit:+ on top of ${built_commit:0:7}};"
    echo "    tagging $TAG_COMMIT, the commit that set the version to $VERSION:"
    echo "    $(git -C "$ROOT" log -1 --format='%h %s' "$TAG_COMMIT")"
    echo "    (pass --commit <sha> to choose another)"
    if [ -n "$built_commit" ]; then
        git -C "$ROOT" merge-base --is-ancestor "$built_commit" "$TAG_COMMIT" || die \
            "$TAG_COMMIT does not contain the recorded build commit $built_commit."
    fi
fi
git -C "$ROOT" merge-base --is-ancestor "$TAG_COMMIT" HEAD || die \
    "$TAG_COMMIT is not on this branch: pushing the branch would not publish it."

#--- the Windows build runs from the tag, so the tag must have it ---------
if [ "$WINDOWS" = 1 ]; then
    git -C "$ROOT" cat-file -e "$TAG_COMMIT:.github/workflows/$WIN_WORKFLOW" 2>/dev/null || die \
        "the commit to tag, ${TAG_COMMIT:0:7}, has no .github/workflows/$WIN_WORKFLOW,
so the Windows installer can't be built from $TAG. The workflow runs from the tag
and builds that commit, so the Windows build must be committed before the
version bump that is tagged. Either publish the Mac .pkg alone with
--no-windows, or release a new version made after the Windows build landed."
    say "the tagged commit has the Windows build ($WIN_WORKFLOW)"
fi

#--- the tag and the release must not exist already ----------------------
if git -C "$ROOT" rev-parse -q --verify "refs/tags/$TAG" >/dev/null; then
    die "tag $TAG already exists here (at $(git -C "$ROOT" rev-list -n1 "$TAG")). A tag is never moved: bump the version."
fi
remote_tags="$(git -C "$ROOT" ls-remote --tags "$REMOTE" 2>/dev/null)" || die "could not reach $REMOTE to check for $TAG."
printf '%s\n' "$remote_tags" | grep -Eq "refs/tags/$TAG(\^\{\})?\$" && die "tag $TAG is already on $REMOTE. Bump the version."
if gh release view "$TAG" --repo "$repo" >/dev/null 2>&1; then
    die "a GitHub release $TAG already exists in $repo."
fi
say "no tag or release $TAG yet, here or on GitHub"

#--- publish: branch, tag, release ---------------------------------------
branch="$(git -C "$ROOT" rev-parse --abbrev-ref HEAD)"
say "pushing $branch"
run git -C "$ROOT" push "$REMOTE" "$branch"

say "tagging $TAG at $TAG_COMMIT and pushing the tag"
run git -C "$ROOT" tag -a "$TAG" -m "$NAME $VERSION" "$TAG_COMMIT"
run git -C "$ROOT" push "$REMOTE" "refs/tags/$TAG"

say "creating the GitHub release"
run gh release create "$TAG" "$PKG" --repo "$repo" --title "$NAME $VERSION" --notes-file "$NOTES" --verify-tag

#--- the Windows installer, built by GitHub Actions from the same tag -----
WIN_SETUP="$NAME-$VERSION-windows-setup.exe"
WIN_ZIP="$NAME-$VERSION-windows-portable.zip"
win_ok=0
if [ "$WINDOWS" = 1 ]; then
    say "starting the Windows build ($WIN_WORKFLOW) on $TAG"
    run gh workflow run "$WIN_WORKFLOW" --repo "$repo" --ref "$TAG" -f tag="$TAG"
    if [ "$DRY_RUN" = 1 ]; then
        echo "    [dry run] would then find that run (gh run list --workflow $WIN_WORKFLOW --branch $TAG),"
        echo "              wait for it with gh run watch <id> --exit-status, and print the installer's URL"
    else
        # a dispatched run takes a few seconds to be listed
        run_id=""
        for _ in $(seq 1 30); do
            sleep 3
            run_id="$(gh run list --repo "$repo" --workflow "$WIN_WORKFLOW" --branch "$TAG" --event workflow_dispatch \
                      --limit 1 --json databaseId --jq '.[0].databaseId // empty' 2>/dev/null || true)"
            [ -n "$run_id" ] && break
        done
        if [ -z "$run_id" ]; then
            echo "publish-release: the Windows build was started but didn't show up to watch." >&2
            echo "    See https://github.com/$repo/actions/workflows/$WIN_WORKFLOW" >&2
        else
            echo "    https://github.com/$repo/actions/runs/$run_id"
            if gh run watch "$run_id" --repo "$repo" --exit-status; then
                win_ok=1
            else
                echo >&2
                echo "publish-release: the Windows build FAILED. The Mac release is already published." >&2
                echo "    The log:   gh run view $run_id --repo $repo --log-failed" >&2
                echo "    Fix it, then build the installer again for this release:" >&2
                echo "               gh workflow run $WIN_WORKFLOW --repo $repo --ref $TAG -f tag=$TAG" >&2
                echo "    (a fix on main can't change $TAG's source: if the fix is in the code," >&2
                echo "     release a new version rather than moving the tag)" >&2
            fi
        fi
    fi
fi

echo
if [ "$DRY_RUN" = 1 ]; then
    say "[dry run] nothing was pushed, tagged or published. When it is, the release will be at:"
else
    say "published"
fi
echo
echo "      https://github.com/$repo/releases/tag/$TAG"
echo "      https://github.com/$repo/releases/download/$TAG/$NAME-$VERSION.pkg"
if [ "$WINDOWS" = 1 ] && { [ "$DRY_RUN" = 1 ] || [ "$win_ok" = 1 ]; }; then
    echo "      https://github.com/$repo/releases/download/$TAG/$WIN_SETUP"
    echo "      https://github.com/$repo/releases/download/$TAG/$WIN_ZIP"
    echo "      (each with its .sha256 beside it)"
fi
echo
echo "    The .pkg (and the Windows setup.exe and zip) are RELEASE ASSETS: under Releases, not in the"
echo "    repository's file list. Download it from that URL in a browser and"
echo "    install from the download - a browser sets the quarantine attribute"
echo "    that makes Gatekeeper check it; curl and scp do not."
