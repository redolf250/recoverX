# RecoverX

Advanced digital forensics & data recovery platform (C++20 core, Qt 6/QML UI). See the SRS in the repo root
and `docs/`.

Latest release (binaries + changelog): https://github.com/redolf250/recoverX/releases/latest

Anyone is welcome to contribute - bug reports, fixes, and new features alike. See
`CONTRIBUTING.md` for how to build, test, and (for maintainers) release.
Licensed under the [MIT License](LICENSE); third-party dependency licenses (Qt, SQLite, OpenSSL)
are listed in `THIRD_PARTY_NOTICES.md`.

## Build (Windows / MSYS2 UCRT64)
```
cmake -S . -B build -G Ninja -DRX_BUILD_GUI=OFF
cmake --build build
ctest --test-dir build --output-on-failure
```
`recoverx_core` is Qt-free; `rxcli` is the headless front end.

## Encrypted volumes
`rxcli encryption --source <file>` detects LUKS1/LUKS2/BitLocker/possible encryption, no credential needed.
`rxcli unlock --source <file> --password <pw|-> --out <image>` unlocks a LUKS1 (aes-xts-plain64) container with a
user-supplied passphrase and writes the plaintext to a new image, which then works with `parts`/`scan`/`recover` like
any other image. RecoverX never bypasses encryption; see `docs/SRS_ERRATA.md` E-7 for exactly what is and isn't
supported, and why.

## Desktop app (Qt 6 / QML)
```
cmake -S . -B build -G Ninja            # -DRX_BUILD_GUI=OFF to skip the app
cmake --build build
build/app/RecoverX.exe                  # or: RecoverX.exe --image demo.img
build/tests/rx_make_demo.exe demo.img   # synthetic disk image for trying it out
```
Headless UI verification: `RecoverX --screenshot out.png --page 4 --image demo.img --scan`.
`RECOVERX_SETTINGS_FILE=<ini>` redirects settings storage (used by tests).

Pages: Overview, Devices, New Recovery (guided wizard), Acquisition, Scan Results (filter, sort, preview, selective recovery),
Hex Viewer, Settings (incl. support matrix).
