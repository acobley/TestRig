# ---------------------------------------------------------------------------
# TestRig - Authenticode-sign files with the certificate held in GitHub
# secrets. Used by .github/workflows/build.yml and windows-release.yml.
#
#   pwsh installer/windows/sign.ps1 <file> [<file> ...]
#
# Reads WIN_CERT_PFX_BASE64 (the .pfx, base64) and WIN_CERT_PASSWORD from
# the environment. The workflow only calls this when the first is set, so a
# fork or a repo without the secrets still builds, unsigned.
#
# The certificate is SELF-SIGNED, the same one WornVinyl uses (installer/
# README.md, Windows signing): Windows shows the publisher only on a PC that
# trusts it. It proves the file has not
# changed since it was signed; it does not stop SmartScreen.
# ---------------------------------------------------------------------------
param([Parameter(Mandatory = $true, ValueFromRemainingArguments = $true)] [string[]] $Files)
$ErrorActionPreference = 'Stop'

if (-not $env:WIN_CERT_PFX_BASE64) { throw 'WIN_CERT_PFX_BASE64 is not set' }

$signtool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\signtool.exe" |
    Sort-Object FullName -Descending | Select-Object -First 1
if (-not $signtool) { throw 'signtool.exe not found (Windows SDK missing?)' }

$pfx = Join-Path $env:RUNNER_TEMP 'codesign.pfx'
[IO.File]::WriteAllBytes($pfx, [Convert]::FromBase64String($env:WIN_CERT_PFX_BASE64))
try {
    foreach ($f in $Files) {
        # The timestamp keeps the signature valid after the certificate
        # expires. Timestamp servers are occasionally slow: three tries.
        $ok = $false
        foreach ($try in 1..3) {
            & $signtool.FullName sign /f $pfx /p $env:WIN_CERT_PASSWORD /fd SHA256 `
                /tr http://timestamp.digicert.com /td SHA256 /d 'TestRig' $f
            if ($LASTEXITCODE -eq 0) { $ok = $true; break }
            Start-Sleep -Seconds (5 * $try)
        }
        if (-not $ok) { throw "signing failed: $f" }
        # Self-signed, so Windows cannot chain it to a trusted root and
        # 'signtool verify' would fail: report what Windows sees instead.
        $sig = Get-AuthenticodeSignature $f
        Write-Host "signed: $f  [$($sig.SignerCertificate.Subject)]  status: $($sig.Status)"
    }
} finally {
    Remove-Item $pfx -Force -ErrorAction SilentlyContinue
}
