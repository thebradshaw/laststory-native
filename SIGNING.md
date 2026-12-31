# Sign The Last Story Native 0.5.2

The Android app uses `org.laststory.nativeport.wiikit.portable` and version code **58**. To update an existing 0.44 through 0.5.1 installation in place, use the same signing key.

For normal installation, use the [signed APK](https://github.com/JS-linger/last_story_android_port/releases/download/v0.5.2/The-Last-Story-Native-0.5.2-arm64-v8a.apk). The Windows script below is for the release maintainer. For independent builds, follow [Build from source](#build-from-source) and [Manual signing](#manual-signing) with your own key.

## Portable signing on Windows

1. On the Windows PC used for 0.44, extract the release kit to a writable folder. Leave the unsigned APK beside [Sign-LastStory-0.5.2.cmd](Sign-LastStory-0.5.2.cmd).
2. Double-click the script. It expects your original key at `%USERPROFILE%\AndroidSigning\laststory-release.p12` with alias `laststory`. If the key is missing, restore your backup. The script cannot create or replace the key.
3. Review the [Android SDK terms](https://developer.android.com/studio#terms) and enter **Y** if you accept. Enter your keystore password locally when Java prompts you. Typing stays hidden. Keep your key and password private.
4. Wait for **Signed and verified**. The script writes `The-Last-Story-Native-0.5.2-arm64-v8a.apk` and its `.apk.sha256` checksum beside the unsigned APK. Move any earlier signed outputs elsewhere before rerunning.

The script checks this exact unsigned APK before downloading about 103 MiB of portable tools. It verifies the downloads, 16 KiB alignment, APK v3 signature and signing certificate. If a check fails, stop and check the original inputs.

| Check | SHA-256 |
| --- | --- |
| Unsigned 0.5.2 APK | `ad37fc89fe12e69f859631d1e4b8361129fb1e72dc1a5be1e1af477de71d04f0` |
| Public [0.44 signing certificate](https://github.com/JS-linger/last_story_android_port/releases/tag/v0.44) | `996eccf9603e0b500fce12c13b0af3b33edda13cb2fc56892038ce415e9556a7` |

Continue to [Test and publish](#test-and-publish). For independent builds, follow [Build from source](#build-from-source) and [Manual signing](#manual-signing) with your own key.

## Manual signing

Use this route for a local build or an existing Android toolchain. The Python helper checks the package, payload and signature.

### 1. Prepare the Windows PC

1. Install Python 3.12 or newer, a JDK 21 distribution with `keytool.exe` and Android SDK Build Tools **36.0.0**. In Android Studio go to **SDK Manager → SDK Tools → Show Package Details** to select that version. The Build Tools include AAPT2, zipalign and apksigner.
2. Download and extract the [v0.5.2 source archive](https://github.com/JS-linger/last_story_android_port/archive/refs/tags/v0.5.2.zip). Open PowerShell **inside the extracted folder that contains README.md and android/**.
3. Copy your unsigned APK to Downloads. For the supplied file, compare its SHA-256 with the value above before signing. For a local build, use the checksum you recorded when you built it.
4. In the commands below, set the JDK and SDK paths to the locations on your machine. If JAVA_HOME already points to JDK 21, keep it. Both paths must point to the installation directories, without a trailing bin.

```powershell
$env:JAVA_HOME = "C:\Program Files\Java\jdk-21"
$env:ANDROID_HOME = "$env:LOCALAPPDATA\Android\Sdk"
$apk = "$HOME\Downloads\The-Last-Story-Native-0.5.2-arm64-v8a-unsigned.apk"
$keys = "$HOME\AndroidSigning"
$key = "$keys\laststory-release.p12"
py -3 --version
& "$env:JAVA_HOME\bin\java.exe" -version
& "$env:ANDROID_HOME\build-tools\36.0.0\aapt2.exe" version
Get-FileHash -Algorithm SHA256 -LiteralPath $apk | Format-List
```

### 2. Create a key only for an independent build

For the public update, skip this step and use the existing 0.44 key in step 3. Only create a new key if you are starting a separate distribution. A build signed with your own key cannot update the public app.

```powershell
New-Item -ItemType Directory -Force -Path $keys | Out-Null
if (Test-Path -LiteralPath $key) { throw "Key already exists. Keep it and skip key creation." }
& "$env:JAVA_HOME\bin\keytool.exe" -genkeypair -storetype PKCS12 -keystore $key -alias laststory -keyalg RSA -keysize 3072 -sigalg SHA256withRSA -validity 10000 -dname "CN=Last Story Android Community Release"
```

Enter a long, unique password at the prompt. The certificate name is public. Use a neutral name you are comfortable sharing. Save the password in a password manager and make an encrypted offline backup of the keystore. Never upload the keystore or commit it to Git. Keep it outside the project and any public or shared sync folder.

### 3. Sign and verify

```powershell
py -3 .\android\device\sign_release.py --apk "$apk" --keystore "$key"
if ($LASTEXITCODE -ne 0) { throw "Signing or verification failed" }
```

If you have the trusted unsigned SHA-256, append `--expect-sha256 YOUR_64_HEX_DIGITS` to the command for an automatic check. Enter the keystore password when prompted. The script checks the edition, expected payload, vibration permission, ARM64 libraries, 16 KiB alignment and signature. It also checks for a development certificate. It leaves the input unchanged and writes these two files beside it.

- `The-Last-Story-Native-0.5.2-arm64-v8a.apk` is the installable APK.
- `The-Last-Story-Native-0.5.2-arm64-v8a.apk.sha256` identifies those signed bytes.

Record the printed **Signer #1 certificate SHA-256 digest**. This is the public signing fingerprint. It stays the same across builds using that key. The APK checksum changes with the contents. Move any previous signed output to a safe location before running the helper again.

For the official update, use this command in place of the example above to check the public 0.44 certificate. For other distributions, substitute your own fingerprint.

```powershell
$cert = "996eccf9603e0b500fce12c13b0af3b33edda13cb2fc56892038ce415e9556a7"
py -3 .\android\device\sign_release.py --apk "$apk" --keystore "$key" --expect-cert "$cert"
```

The helper rejects an unexpected certificate before moving the candidate into place. Do not edit or realign a signed APK. Windows may show APK files as ZIP archives. Keep the original extension.

## Build from source

Use Ubuntu 24.04 on Linux x86-64 or under WSL2.

This route builds all project-specific Java and native components, the installer and the replacement GNU libiconv library. It uses standard SDKs and pinned upstream binaries for Clang, LLD and CPython. It takes no prior APK, retail disc, extracted game, generated game code or signing credentials.

On Windows, install Ubuntu 24.04 under WSL2 with `wsl --install -d Ubuntu-24.04` if needed. Inside Ubuntu, use the **Linux** Android command-line tools from [Android Developers](https://developer.android.com/studio#command-tools). Extract them so that `$HOME/Android/Sdk/cmdline-tools/latest/bin/sdkmanager` exists. Keep the build on the Linux filesystem, for example under `~/src`. Running a Windows SDK from WSL will not provide the Linux toolchain.

```bash
sudo apt update
sudo apt install -y git ca-certificates unzip build-essential cmake ninja-build dpkg xz-utils python3 openjdk-21-jdk-headless
export JAVA_HOME=/usr/lib/jvm/java-21-openjdk-amd64
export ANDROID_HOME="$HOME/Android/Sdk"
export ANDROID_NDK_HOME="$ANDROID_HOME/ndk/28.2.13676358"
export PATH="$JAVA_HOME/bin:$ANDROID_HOME/cmdline-tools/latest/bin:$ANDROID_HOME/build-tools/36.0.0:$PATH"
sdkmanager --sdk_root="$ANDROID_HOME" "platforms;android-36" "build-tools;36.0.0" "ndk;28.2.13676358"
```

Review the SDK licence prompts. Check out the v0.5.2 tag or extract the matching source archive. From the folder containing README.md, run

```bash
bash android/tests/source.sh
python3 android/device/build_device.py
sha256sum build/android/device/*-unsigned.apk
```

The first build downloads roughly 85 MiB of pinned dependencies in addition to the installed SDK and NDK. See [toolchain details](android/device/toolchain/README.md) for the dependency list and checksums. A download failure or a hash mismatch stops the build. Retain the verified `build/android/device-downloads/` directory privately so future builds can use `python3 android/device/build_device.py --offline`. The four SDL and RVZ source archives are in `build/`. A clean build with a separate populated cache can use `--cache /path/to/cache --offline`.

For signing on Windows, copy the unsigned output from WSL2 to a separate folder in Windows and follow [Manual signing](#manual-signing). The example uses Downloads. Replace YOUR_WINDOWS_USER with your account folder name and move any earlier APK with the same name out of Downloads first.

```bash
cp -i build/android/device/The-Last-Story-Native-0.5.2-arm64-v8a-unsigned.apk "/mnt/c/Users/YOUR_WINDOWS_USER/Downloads/"
```

Alternatively, on Linux use the same helper with `python3 android/device/sign_release.py --keystore "$HOME/AndroidSigning/laststory-release.p12"` after generating your external key with the same keytool arguments. Its default input is the aligned installer under `build/android/device/`.

## Test and publish

1. Save in regular **Play** on 0.44 through 0.5.1, exit to the launcher and install the signed update over the app. Keep its data intact. An external backup is optional. Check that the existing save loads without restoring a backup.
2. Wait for **Play** and look for **Updated using cached ARM64 code. No recompilation needed.** A missing or invalid cache can trigger a rebuild. Verify your existing save, settings and English audio. Restart and check that the launcher reuses the compiled library.
3. Follow the [Japanese voices guide](android/undub/README.md). Check dialogue, subtitles, movie audio and language switching. No game or voice patch is bundled.
4. Test A/B and X/Y together and separately in gameplay. Try an extracted DDS pack and check **Settings → Advanced → Last performance**. Switch back to the original textures.
5. Verify the default renderer path under **Last performance** and check a busy scene for flicker or missing geometry. Use the [primitive restart comparison](android/device/RESTART.md) to check draw counts and display gaps.
6. With Smooth 60 enabled, check the player and sword shadows while moving. See the [shadow replay guide](android/device/README.md#character-shadows).
7. Check both camera pans and the language options with the [0.5.2 test procedure](android/device/PACING052.md).
8. Follow the [release procedure](DISTRIBUTION.md#release-procedure) and publish the signed APK and matching checksum with the tagged source.

[Android app signing](https://developer.android.com/studio/publish/app-signing) · [apksigner](https://developer.android.com/tools/apksigner) · [zipalign](https://developer.android.com/tools/zipalign)
