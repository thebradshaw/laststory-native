@echo off
setlocal EnableExtensions DisableDelayedExpansion
set "TLS_SIGN_FILE=%~f0"
set "JAVA_TOOL_OPTIONS="
set "_JAVA_OPTIONS="
set "JDK_JAVA_OPTIONS="
set "CLASSPATH="
pushd "%SystemRoot%\System32" || exit /b 1
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -Command "$ErrorActionPreference='Stop'; $source=[IO.File]::ReadAllText($env:TLS_SIGN_FILE); & ([scriptblock]::Create(($source -split '(?m)^# PowerShell body\r?$',2)[1]))"
set "TLS_RESULT=%ERRORLEVEL%"
popd
echo.
if not "%TLS_RESULT%"=="0" echo Signing did not complete. See the message above.
pause
exit /b %TLS_RESULT%

# PowerShell body
# Windows 10/11 x64. All paths come from this file's directory or your profile.
# Only Java prompts for passwords. They are never passed through this script.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$base = [IO.Path]::GetDirectoryName($env:TLS_SIGN_FILE)
$name = 'The-Last-Story-Native-0.5.2-arm64-v8a'
$unsigned = Join-Path $base "$name-unsigned.apk"
$signed = Join-Path $base "$name.apk"
$checksum = "$signed.sha256"
$keyDir = Join-Path $env:USERPROFILE 'AndroidSigning'
$key = Join-Path $keyDir 'laststory-release.p12'
$pin = Join-Path $keyDir 'laststory-release.cert.sha256'
$expected = 'ad37fc89fe12e69f859631d1e4b8361129fb1e72dc1a5be1e1af477de71d04f0'
$releaseCert = '996eccf9603e0b500fce12c13b0af3b33edda13cb2fc56892038ce415e9556a7' # Public certificate of v0.44
$work = $null

function Assert-Hash($file, $expectedHash) {
    $actual = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash
    if ($actual -ne $expectedHash) {
        throw "SHA-256 mismatch for $file. Stop and get a fresh copy of the original file."
    }
}

function Get-PortableTool($label, $url, $hash, $folder) {
    Write-Host "Downloading and checking $label ..."
    $archive = Join-Path $work "$folder.zip"
    for ($attempt = 1; $attempt -le 3; $attempt++) {
        try {
            Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $archive -TimeoutSec 300
            break
        } catch {
            if ($attempt -eq 3) { throw "Cannot download $label. $($_.Exception.Message)" }
            Write-Host 'Download interrupted. Retrying ...'
            Start-Sleep -Seconds 2
        }
    }
    Assert-Hash $archive $hash
    [IO.Compression.ZipFile]::ExtractToDirectory($archive, (Join-Path $work $folder))
    [IO.File]::Delete($archive)
}

function Write-NewText($file, $text) {
    $stream = [IO.File]::Open($file, 'CreateNew', 'Write', 'None')
    try {
        $bytes = [Text.Encoding]::ASCII.GetBytes($text + [Environment]::NewLine)
        $stream.Write($bytes, 0, $bytes.Length)
    } finally { $stream.Dispose() }
}

try {
    Write-Host 'The Last Story Native 0.5.2  |  Sign the release APK' -ForegroundColor Cyan
    if (-not [Environment]::Is64BitOperatingSystem) { throw 'Use 64-bit Windows.' }
    if (-not [IO.File]::Exists($unsigned)) {
        throw "Put this script in the same folder as $name-unsigned.apk and try again."
    }
    if ((Test-Path -LiteralPath $signed) -or (Test-Path -LiteralPath $checksum)) {
        throw "Move the previous signed APK and its .sha256 file to a safe folder first. Existing files will be kept."
    }
    if (-not [IO.File]::Exists($key)) {
        throw "Restore the original 0.44 keystore at $key. A new key cannot update existing installs."
    }
    if ([IO.File]::Exists($pin) -and [IO.File]::ReadAllText($pin).Trim() -ne $releaseCert) {
        throw 'The saved certificate differs from the public 0.44 release. Check your original backup.'
    }
    $work = Join-Path ([IO.Path]::GetTempPath()) ('TLS052-' + [Guid]::NewGuid().ToString('N'))
    [void][IO.Directory]::CreateDirectory($work)
    $apk = Join-Path $work 'unsigned.apk'
    [IO.File]::Copy($unsigned, $apk, $false)
    Assert-Hash $apk $expected
    Write-Host 'Original 0.5.2 APK verified.'
    Write-Host "Using the existing 0.44 release key at $key"
    Write-Host 'Portable tools download about 103 MiB. They are removed when finished.'
    Write-Host 'Google Android SDK licence terms at https://developer.android.com/studio#terms'
    if ((Read-Host 'Accept the SDK terms and continue? [Y/N]') -ne 'Y') {
        Write-Host 'Cancelled.'
        exit 2
    }

    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    Get-PortableTool 'Temurin Java 21' 'https://github.com/adoptium/temurin21-binaries/releases/download/jdk-21.0.13.1%2B2/OpenJDK21U-jre_x64_windows_hotspot_21.0.13.1_2.zip' 'e15ee1e54a5a3b38027a09cedfa87bc3348d7dd3ce50866dd3d9671d7fffc6c1' 'java'
    Get-PortableTool 'Android Build Tools 36.0.0' 'https://dl.google.com/android/repository/build-tools_r36_windows.zip' 'aa1095cb14d83e483818a748a2c06faaeb8e601561b06a356a119a1b2ca280d3' 'sdk'
    $bin = Join-Path $work 'java/jdk-21.0.13.1+2-jre/bin'
    $java = Join-Path $bin 'java.exe'
    $align = Join-Path $work 'sdk/android-16/zipalign.exe'
    $jar = Join-Path $work 'sdk/android-16/lib/apksigner.jar'
    $candidate = Join-Path $work 'signed.apk'
    & $align -c -P 16 4 $apk
    if ($LASTEXITCODE -ne 0) { throw 'Unsigned APK alignment check failed.' }

    Write-Host 'Enter the signing key password to sign 0.5.2.'
    & $java '-Duser.language=en' -jar $jar sign --ks $key --ks-key-alias laststory --v4-signing-enabled false --out $candidate $apk
    if ($LASTEXITCODE -ne 0) { throw "Signing failed. Check the password and alias laststory. Your key remains at $key." }

    Write-Host 'Checking the signed APK ...'
    & $align -c -P 16 4 $candidate
    if ($LASTEXITCODE -ne 0) { throw 'Signed APK alignment check failed.' }
    $report = (& $java '-Duser.language=en' -jar $jar verify --verbose --print-certs $candidate) -join [Environment]::NewLine
    if ($LASTEXITCODE -ne 0 -or $report -notmatch '(?m)^Verified using v3 scheme .*: true\r?$' -or
        $report -notmatch '(?m)^Number of signers: 1\r?$' -or $report -match 'Android Debug') {
        throw 'Expected one verified release signer with an APK v3 signature.'
    }
    if ($report -notmatch '(?m)^Signer #1 certificate SHA-256 digest: ([a-f0-9]{64})\r?$') {
        throw 'Could not read the signing certificate fingerprint.'
    }
    $cert = $Matches[1].ToLowerInvariant()
    if ($cert -ne $releaseCert) {
        throw 'This key cannot update the existing 0.44 through 0.5.1 app. Restore the original release key.'
    }
    if (Test-Path -LiteralPath $pin) {
        if ([IO.File]::ReadAllText($pin).Trim() -ne $cert) { throw 'The signing certificate has changed. Restore the original key.' }
    } else {
        Write-NewText $pin $cert
    }

    $digest = (Get-FileHash -LiteralPath $candidate -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::Copy($candidate, $signed, $false)
    Assert-Hash $signed $digest
    Write-NewText $checksum "$digest  $name.apk"
    Write-Host ''
    Write-Host 'Signed and verified.' -ForegroundColor Green
    Write-Host "APK          $signed"
    Write-Host "Checksum     $checksum"
    Write-Host "Certificate  $cert"
    Write-Host "Keep $key private. Back it up before publishing." -ForegroundColor Yellow
} catch {
    Write-Host ''
    Write-Host $_.Exception.Message -ForegroundColor Red
    exit 1
} finally {
    if ($work -and [IO.Directory]::Exists($work)) {
        Remove-Item -LiteralPath $work -Force -Recurse -ErrorAction SilentlyContinue
    }
}
exit 0
