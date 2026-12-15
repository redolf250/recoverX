# RecoverX

Advanced digital forensics & data recovery platform (C++20 core, Qt 6/QML UI). See the SRS in the repo root
and `docs/`.

## Build (Windows / MSYS2 UCRT64)
```
cmake -S . -B build -G Ninja -DRX_BUILD_GUI=OFF
cmake --build build
ctest --test-dir build --output-on-failure
```
`recoverx_core` is Qt-free; `rxcli` is the headless front end.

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
