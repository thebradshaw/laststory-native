# Optional hybrid preview and private variants

For the main [0.5.2 on-device edition](device/README.md), use the [release build and signing guide](../SIGNING.md). This developer guide covers the private desktop-compiled variant and the separate hybrid preview. Each player can build a personal static APK locally with `python3 android/build.py --rvz "/path/to/your-game.rvz" --jobs 4`. Keep the output local. Review a fresh source tree with the [repository checklist](#files-to-exclude). Verify the source suite before building anything for distribution.

The Android preview is an unofficial, offline ARM64 application. It reads an original US Wii image of The Last Story (SLSEXJ) chosen by the player. The APK contains the runtime, importer, a small synthetic diagnostic and original launcher artwork. It uses the hybrid CPU path. Private static builds contain translated code from the player's disc and must stay private.

## Build and check

Use Linux x86-64, Git, Python 3.12+, JDK 21 and the [Android toolchain](README.md#optional-developer-builds-on-a-pc). The repository includes the required WiiKit files.

```sh
bash android/tests/source.sh
bash android/tests/public.sh
```

This is the separate hybrid job in the repository workflow. It runs the release tests, builds with `--public`, checks the signature, alignment, launcher and file inventory, and prints the APK checksum. The GitHub workflow runs the same script on Android pull requests and manual dispatch. It has read-only repository access. It never signs with release credentials, uploads builds or publishes releases.

| Build | Android ID | Purpose |
| --- | --- | --- |
| `--public` | `org.laststory.nativeport.preview.portable` | Local preview, locally generated test key |
| `--public --release` | `org.laststory.nativeport.android.portable` | Maintainer build with an external key |
| `--portable` | `org.laststory.nativeport.portable` | Legacy development install and local hybrid testing |
| `--rvz …` or `--portable --static-inputs …` | `org.laststory.nativeport.static.portable` | Private static translation, never distribute |

All installs keep data in their own Android sandbox. Switching IDs requires a fresh import. Updating an install requires the same ID and signing certificate. If you change app IDs, [transfer your saves](SAVES.md) and check your progress before removing the original installation.

## Hybrid preview release gate

1. Start from a clean checkout. Run the public tests without a game image. Review new source files, earlier commits, submodules and licences before making a repository public.
2. Set `TLS_KEYSTORE` to an external keystore path, `TLS_KEY_ALIAS` to the signing alias, and provide `TLS_STORE_PASS` and `TLS_KEY_PASS` in a trusted local environment. Do not store any of them in the repository or use a release key on pull requests. Back up the key separately.
3. Run `python3 android/build.py --public --release`. Only the hybrid ARM64 route accepts this flag. Game paths, private input archives and external system files are rejected. An unsigned archive check runs before signing and a second check runs on the signed APK. The checks cover the package inventory and the native dispatch table. They cannot replace source review.
4. Test a clean install and an update on physical ARM64 hardware. Check an interrupted import, relaunch, save persistence, touch, physical controls, suspend and resume, audio, and a sustained gameplay session. Exercise the **hybrid** build even if a private static build runs well. Test signature continuity before offering updates.
5. Verify that GitHub’s **Source code (zip)** for the tag contains the matching source, pinned dependencies and build instructions. Review the notices, original icon, release notes, known limitations and third-party attribution. Attach only the reviewed hybrid release APK and checksums after approval. Avoid wildcard uploads from a build folder.

### Files to exclude

Keep game images, extracted folders, input exports, translated game source, saves, tickets, keys, signed private APKs, recordings and player traces outside a public checkout. Some traces contain images, game state or device details. Use only synthetic test fixtures in issue reports. Check staged files with `git diff --cached --stat` and `git ls-files`. Ignore rules only cover untracked files.

### Current limitations

Public gameplay and thermal behaviour on target devices still need validation. The hybrid default is 1× at 30 FPS. Smooth 60 adds interpolated pictures to roughly 30 game updates per second. Hard camera cuts deliberately omit the intermediate picture. The public build cannot use the private static benchmark or experimental native 60 mode. A preview signed with a different development key cannot replace an existing preview in place.

This project is unaffiliated with Mistwalker, AQ Interactive, Nintendo or XSEED. The game and trademarks belong to their respective owners. See the [licence and dependency notes](README.md#licence).
