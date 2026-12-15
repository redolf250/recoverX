# Third-party notices (SRS §4.5)

RecoverX (the packaged application: `RecoverX.exe`, `rxcli.exe`, and their bundled runtime files)
dynamically links the following third-party libraries. Each is distributed as a shared library
(DLL) alongside the application, not statically linked, so none of their source code is contained
in RecoverX's own binaries.

| Library | Used for | License | Linked as |
|---|---|---|---|
| Qt 6 (Core, Gui, Qml, Quick, QuickControls2, Concurrent) | the desktop user interface | LGPL v3 (with parts available under GPL v2/v3 or the Qt Commercial License; this build uses the LGPL v3 terms) - see <https://www.qt.io/licensing/> and <https://doc.qt.io/qt-6/licensing.html> | shared (`Qt6*.dll`) |
| SQLite | session/investigation storage | Public domain - see <https://www.sqlite.org/copyright.html> | shared (`libsqlite3-0.dll`) |
| OpenSSL (libcrypto) | LUKS1 volume unlock (PBKDF2, AES-XTS, SHA-1) | Apache License 2.0 - see <https://www.openssl.org/source/license.html> | shared (`libcrypto-*.dll`) |

Because Qt is linked dynamically, you may replace the bundled Qt DLLs with a compatible version of
your own (per LGPL v3 §4). The MinGW/UCRT runtime DLLs bundled alongside RecoverX for Windows
builds (e.g. `libgcc_s_seh-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll`) are distributed under
the GCC Runtime Library Exception to the GPL and are not subject to the GPL's copyleft terms for
code linked against them.

## Not shipped (build/test/development tools only)
GoogleTest (BSD-3-Clause), the Argon2 reference library, and NSIS are used only to build and test
this project; none of them is linked into, or distributed as part of, the released application.

## Obtaining source
Qt's and OpenSSL's own source is available from their respective upstream projects at the URLs
above; this project does not modify either library's source.
