# TestRig installer

`build-installer.sh` makes `installer/TestRig-<version>.pkg`, which installs

| Choice | Installs | |
|---|---|---|
| TestRig | `/Applications/TestRig.app` | required |
| Command-line tool | `/usr/local/bin/TestRigCli` | optional, on by default |

FaultySynth and FaultyFX (the test fixtures) are never packaged. The version
is `APP_VERSION` in `CMakeLists.txt`; there is no second copy.

## Release build

```bash
JUCE_DIR=../SimpleDaw/build/_deps/juce-src ./build.sh --no-open --clean --test
installer/build-installer.sh
```

With no arguments it signs, notarises and staples, using the identities and
notary profile in `installer/signing.conf`:

```
SIGN_APP="Developer ID Application: Andy Cobley (34478USYPP)"
SIGN_INSTALLER="Developer ID Installer: Andy Cobley (34478USYPP)"
NOTARY_PROFILE="project6-notary"
```

These are the same two certificates and the same `notarytool` keychain
profile as the plug-in installers: a Developer ID Application certificate
signs any code (app, tool or plug-in), the Developer ID Installer one signs
any `.pkg`, and one notary profile notarises anything from the team. None of
it is secret: the password is in the keychain under the profile's name.
`--sign-app`, `--sign-installer` and `--notarize` override the file (or
`--signing-conf <file>` reads another); `--list-identities` shows what this
Mac has, and a SHA-1 hash also works.

| Command | Writes |
|---|---|
| `installer/build-installer.sh` | `TestRig-<version>.pkg`, signed, notarised, stapled |
| `installer/build-installer.sh --unsigned` (or `--adhoc`) | `TestRig-<version>-unsigned.pkg`, ad-hoc: fine on this Mac, refused by Gatekeeper once downloaded |
| `installer/build-installer.sh --force` | rebuilds a notarised `TestRig-<version>.pkg`, keeping the old one as `TestRig-<version>.pkg.previous` |

An unsigned build never writes `TestRig-<version>.pkg` and never touches
`.built-from`, so it can't replace or confuse the release package.

**A notarised `TestRig-<version>.pkg` is a release.** If one is already
there, the script refuses unless `--force`. If the code changed, bump
`APP_VERSION` instead: that version may already be on GitHub, and a
published version is never rebuilt. (If the local copy is lost, the
published one is byte-identical:
`gh release download v<version> -p 'TestRig-<version>.pkg' -D installer`.)

Before building anything the script checks that both identities are in the
keychain (and names a doubled space if that's the cause) and that the notary
profile works (`xcrun notarytool history --keychain-profile ...`). It also
stops for a Distribution inside the archive whose `pkg-ref`s don't resolve.
After notarising it staples the ticket and asks Gatekeeper
(`spctl --assess --type install`), and fails unless the answer is
`source=Notarized Developer ID`. On a rejected notarisation it prints
`notarytool log`.

The signed app and tool are left in `installer/build/root-app` and
`installer/build/root-cli` for testing before you ship.

## How an app differs from a plug-in

- **Entitlements.** Notarisation needs the hardened runtime, and a hardened
  app only loads code signed by its own team: every third-party VST3 or AU
  would fail to load. `TestRig.entitlements` sets
  `com.apple.security.cs.disable-library-validation` (essential for a
  plug-in host) and `allow-jit` / `allow-unsigned-executable-memory` (some
  plug-ins need them, and they run in TestRig's process). TestRigCli gets
  the same.
- **Not relocatable.** `app-component.plist` sets `BundleIsRelocatable` to
  false. Otherwise Installer looks for any TestRig.app with the same bundle
  id, such as the one in `build/`, "upgrades" it in place, and nothing lands
  in `/Applications`.
- **Signed inside out**: any nested code, then the app.
- **No build paths in the binaries**: `CMakeLists.txt` maps the source, JUCE
  and build folders with `-ffile-prefix-map`.

## Uninstall

```bash
sudo rm -rf /Applications/TestRig.app /usr/local/bin/TestRigCli
sudo pkgutil --forget com.aecobley.testrig.app.pkg
sudo pkgutil --forget com.aecobley.testrig.cli.pkg
```

## Release notes

Copy `release-notes-template.md` to `release-notes-<version>.md` and fill in
the changes and the SHA-256 the script prints.

## Publishing a release

```bash
installer/publish-release.sh --dry-run     # check everything, print what it would do
installer/publish-release.sh               # push the branch, tag v<version>, create the GitHub release
```

It needs `gh` installed and logged in, a clean tree, and
`installer/TestRig-<version>.pkg` signed, stapled and accepted by Gatekeeper
as Notarized Developer ID, with its SHA-256 in
`installer/release-notes-<version>.md`. It refuses if the tag or release
already exists. The tag goes on the commit the package was built from
(`.built-from`), or, if that build had uncommitted changes such as the
version bump, the commit that set `APP_VERSION` to this version;
`--commit <sha>` overrides. The `.pkg` is a release asset: it appears under
Releases, not in the repository's files.

After creating the release it starts `.github/workflows/windows-release.yml`
on the tag (`gh workflow run windows-release.yml --ref v<version> -f tag=v<version>`),
waits for it with `gh run watch`, and prints the URL of
`TestRig-<version>-windows-setup.exe` and
`TestRig-<version>-windows-portable.zip` (each with its `.sha256`), which the
workflow attaches to the same release. The workflow builds the tagged commit, so that commit must contain
the workflow: the script refuses before doing anything if it doesn't.
`--no-windows` publishes the Mac `.pkg` only. If the Windows build fails, the
Mac release is already out; the script prints the log command and how to run
the workflow again for the same tag.

## Windows signing

The Windows release is an Inno Setup installer,
`TestRig-<version>-windows-setup.exe`, built from `installer/windows/TestRig.iss`
like VocalProcessor's and WornVinyl's (ISCC, installed from Chocolatey if the
runner lacks it). It installs `TestRig.exe` and `README-windows.txt` into
`Program Files\TestRig`, adds a Start menu shortcut (a desktop one if ticked)
and an uninstaller. Beside it the workflow attaches
`TestRig-<version>-windows-portable.zip`: the same signed `TestRig.exe` and
`README-windows.txt` in a folder, to run without installing, for PCs that
refuse installers (university networks). TestRigCli is **not** in the Windows release: CI still
builds it, because `ctest` runs it, but it isn't packaged. By hand on a PC:
`iscc /DAppVersion=<version> installer\windows\TestRig.iss`, after a Release build.

Both are signed the same way as WornVinyl's Windows build, with the same
**self-signed** certificate (publisher "AE Cobley"):
`installer/windows/sign.ps1` signs `TestRig.exe` after the tests, then the
setup.exe once ISCC has built it (SHA-256, DigiCert timestamp), in both
`build.yml` and `windows-release.yml`, when the repository secrets
`WIN_CERT_PFX_BASE64` and `WIN_CERT_PASSWORD` exist. Without them everything
builds unsigned; the "Check for signing certificate" step says which in the log.

A self-signed signature shows the files are unchanged since signing, and on a
PC that has the certificate in *Trusted Root* and *Trusted Publishers* Windows
names "AE Cobley". Everywhere else it still says "Unknown publisher" and
SmartScreen still warns. Removing that needs a certificate from a trusted
authority, or Microsoft's Artifact Signing (formerly Trusted Signing).

The certificate itself is made once and kept out of the repo (`.gitignore`
blocks `*.pfx *.p12 *.key *.crt *.pem *.cer`); WornVinyl's PORTING-NOTES.md,
Windows, has the `openssl` commands. Secrets are per repository, so give
TestRig the same two:

```sh
base64 -i wv-codesign.pfx | gh secret set WIN_CERT_PFX_BASE64 -R acobley/TestRig
gh secret set WIN_CERT_PASSWORD -R acobley/TestRig   # the export password, at the prompt
```
