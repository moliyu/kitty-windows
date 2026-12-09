# Code Signing Policy

This document describes the code signing and privacy policy for **kitty-windows** (`https://github.com/moliyu/kitty-windows`).

## Scope of Signed Artifacts

All official Windows release binaries are built exclusively by GitHub Actions from tagged commits on the `main` branch via [`.github/workflows/windows-release.yml`](.github/workflows/windows-release.yml):

- `kitty.exe` — Native Windows GUI launcher
- `kitten.exe` — Native Windows Go kitten CLI
- `kitty-windows-x86_64-setup.exe` — Inno Setup per-user Windows installer
- `kitty-windows-x86_64.zip` — Self-contained portable archive (contains signed `kitty.exe` and `kitten.exe`)

Every release also publishes `SHA256SUMS.txt` for independent verification.

## Team Roles

- **Project Owner / Maintainer / Approver**: `moliyu` (`https://github.com/moliyu`)
- **Build System**: Automated, publicly auditable GitHub Actions (`windows-latest` hosted runners). No manually built local binaries are uploaded to official releases.

## Privacy Policy

**kitty-windows** is a local terminal emulator based on upstream [kovidgoyal/kitty](https://github.com/kovidgoyal/kitty) under the GPLv3 license.

- It does **not** collect, store, or transmit telemetry, analytics, crash reports, or any personal user data.
- Network connections are only initiated when explicitly requested by the user (e.g., `kitten ssh`, `kitten icat <url>`, `kitten themes`, or `kitten update-self`).

## Code Signing Attribution

*(Prepared for SignPath Foundation open-source code signing)*

Once enrolled, free code signing on Windows will be provided by [SignPath.io](https://signpath.io/), with certificate issued by [SignPath Foundation](https://signpath.org/).
