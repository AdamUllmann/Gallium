# Releasing

A release is a version tag pushed to GitHub. The [Release
workflow](../../.github/workflows/release.yml) then builds the downloads for
Windows, macOS and Linux and makes a draft release on the
[Releases page](https://github.com/AdamUllmann/Gallium/releases), for you to
check and publish.

## Making a release

1. Make sure CI passed on the commit you're releasing, and nothing in
   [Compatibility](COMPATIBILITY.md) broke: open a project and patches saved
   with the previous release, and check they load and sound the same.
2. Pick the version, `MAJOR.MINOR.PATCH`: raise PATCH for fixes, MINOR for
   new features, MAJOR when old patches or projects stop working the same.
   (Before 1.0, MINOR is enough for anything.)
3. Set it in `CMakeLists.txt` (`project(Gallium VERSION ...)`), which is the
   version DAWs show.
4. In `CHANGELOG.md`, rename `## Unreleased` to `## <version>` and add a new,
   empty `## Unreleased` above it. That section becomes the release notes.
5. Commit, then tag and push:

   ```sh
   git tag v0.2.0
   git push origin main v0.2.0
   ```

6. Wait for the Release workflow (Actions tab; around half an hour, most of
   it the Mac build). It makes a draft release with the three downloads.
   Check the notes, then press **Publish release**.

Publishing is what tells people about it. Every Gallium from 0.1.5 on asks GitHub
once a week for this repository's latest release
(`Source/Editor/UpdateChecker.h`) and mentions it if its tag is a higher version than
its own. So, for as long as anyone uses one of those:

- Tags stay as they are now: `v` and numbers with dots. Anything else is ignored.
- The release for everyone has to be the one GitHub calls **Latest**. One marked as a
  pre-release isn't mentioned to anybody.
- The repository can be renamed or moved (GitHub sends the old address on), but don't
  delete it or make another one under its old name.

The workflow fails early if the tag doesn't match the version in
`CMakeLists.txt`, or if `CHANGELOG.md` has no section for it. To fix a
mistake before publishing, delete the draft and the tag
(`git push origin :v0.2.0`, `git tag -d v0.2.0`), fix, and tag again.

To try the build without releasing anything, run the workflow by hand
(Actions → Release → Run workflow). The downloads are attached to that run.

## What's in a download

Each one holds the instrument (Gallium), the effect (Gallium FX) as VST3
(and AU on macOS), the standalone app, `INSTALL.txt` for that system
(from `docs/manual/install/`), `LICENSE.txt`, and in `Licenses/` the font
licences and `THIRD-PARTY-NOTICES.txt`. It's made by
`scripts/package-release.sh`.

The built-in samples need no notice, and have to stay that way: only use
recordings in the public domain (CC0) or your own. One that asks for a credit
asks it of everyone who releases music made with it.
`Resources/Samples/SOURCES.md` says where each one is from.

`THIRD-PARTY-NOTICES.txt` holds the licences of the code JUCE builds into
Gallium (the VST3 SDK, FLAC, Ogg Vorbis, libpng, HarfBuzz, SheenBidi, the
Independent JPEG Group's notice, and Apple's AudioUnitSDK on macOS), taken
from the JUCE it was built with; each requires its notice to go with the
builds. JUCE lists what it includes in its `LICENSE.md`: after changing
`GALLIUM_JUCE_TAG`, check that list against the script, which fails if a
licence file has moved.

Gallium uses JUCE under the JUCE 8 licence, not the AGPLv3. Its free Starter
tier covers up to $20,000 of revenue or funding a year; above that, check
which tier applies before releasing.

- **Windows**: 64-bit, Windows 10 or newer. The C++ runtime is built in, so
  nothing else needs installing.
- **macOS**: universal (Apple Silicon and Intel), macOS 10.15 or newer
  (`CMAKE_OSX_DEPLOYMENT_TARGET` in `CMakeLists.txt`). Not signed with an
  Apple developer ID, so macOS blocks it until the user runs one Terminal
  command (step 1 of the install steps).
- **Linux**: x86_64, built on Ubuntu 22.04 so it runs with glibc 2.35 or
  newer.

## Signing the Mac download later

Signing and notarizing needs an Apple Developer account. With one, the
Package step would sign each bundle with the account's Developer ID
certificate instead of the ad-hoc signature, and the workflow would send the
bundles to Apple's notary service (`xcrun notarytool submit --wait`) and
staple the result to each (`xcrun stapler staple`) before zipping them; the certificate and an
app-specific password go in the repository's Actions secrets. Then
`docs/manual/install/macOS.txt` can drop step 1.
