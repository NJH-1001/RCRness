# Everything the build fetches, each fixed to one exact version.
set(RCR_VERSION 0.2.0)
# The game data of River City Ransom (USA) without the 16-byte file header, as
# lower-case hexadecimal text (CMake cannot hash part of a file). Headers differ
# between good copies, so they do not count. CRC32 of the same data: E9C387EC.
set(ROM_DATA_SHA256 f00626acb61ecd32475b3e75270a610e37dd55b4be777c470e1c98a0e02c6b59)

set(NESRECOMP_URL https://github.com/RetroPortingToolKit/nesrecomp.git)
set(NESRECOMP_COMMIT 74cf00a1181a0d0c1894546e1f286e217e2cea31)
set(RECOMP_UI_URL https://github.com/RetroPortingToolKit/recomp-ui.git)
set(RECOMP_UI_COMMIT 36d229fa934627a2403198de3c595175386c5d73)

set(SDL3_URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz)
set(SDL3_SHA256 60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427)
set(SDL3_DIR_NAME SDL3-3.4.22)
set(SDL2_URL https://github.com/libsdl-org/sdl2-compat/releases/download/release-2.32.76/sdl2-compat-2.32.76.tar.gz)
set(SDL2_SHA256 36494b2094f0db24abdc8881c00ac584dc2e2b610d32cb2ffcd6aeac61eea936)
set(SDL2_DIR_NAME sdl2-compat-2.32.76)

# The code generator needs Python 3.11 or newer; fetched when the computer has none.
set(PYTHON_URL https://github.com/astral-sh/python-build-standalone/releases/download/20261215)
set(PYTHON_NAME cpython-3.13.18+20261215)
set(PYTHON_SHA256_x86_64-pc-windows-msvc 8eeb270d51cc9cd544cb6c314719f170b251859b61016ec7915494d016ef5932)
set(PYTHON_SHA256_x86_64-unknown-linux-gnu ff74eb4cbfedf13968cb04545b4626bbcd1c05bf976f7dbaa625cb5143ef44b7)
set(PYTHON_SHA256_aarch64-apple-darwin d48c41b0e03bb060c3a87e18b00e4b1947671fb0286fa6c9066e1637f40c82c8)
set(PYTHON_SHA256_x86_64-apple-darwin f42a1c210e73a27dcbecb5bafc0ef6733b5d9f2606c73fc714ecef3e3428cfc0)
