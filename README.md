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
