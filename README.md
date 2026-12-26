# Bulb Phaser

![Bulb Phaser User Interface](docs/screenshot.png)

---

An open-source phaser that tries to mimic the character of the classic
Uni-Vibe – including the incandescent lamp's thermal lag, the asymmetric
LDR response, and four all-pass stages – without relying on a digital LFO.

## Formats

- VST3 (Linux, macOS, Windows)
- LV2 (Linux, macOS, Windows)
- AU (macOS)
- Standalone (Linux, macOS, Windows)

## Downloads & Installation

Prebuilt binaries for **Linux (`x86_64`)**, **macOS (Universal `arm64` + `x86_64`, macOS 11+)**, and **Windows (`x86_64`)** are available on the [Releases](https://github.com/HagenBarz/Bulb-Phaser/releases) page as `.zip` archives with matching `.sha256` checksum files.

### Linux (`x86_64`)

```bash
unzip Bulb-Phaser-vX.Y.Z-linux-x86_64.zip
cd Bulb-Phaser-vX.Y.Z-linux-x86_64
./install.sh
```

Supports `--vst3-only`, `--lv2-only`, `--uninstall`, and `sudo ./install.sh --system`.

Manual plugin folders:
- **VST3:** `~/.vst3/Haba the Jut/`
- **LV2:** `~/.lv2/`
- **Standalone:** `~/.local/bin/Bulb Phaser`

### macOS (Universal `arm64` + `x86_64`)

```bash
unzip Bulb-Phaser-vX.Y.Z-macos-universal.zip
cd Bulb-Phaser-vX.Y.Z-macos-universal
./install.sh
```

Release builds are ad-hoc signed (not Apple-notarized); `./install.sh` automatically clears `com.apple.quarantine`. Use `./install.sh --uninstall` to remove.

Manual plugin folders:
- **VST3:** `~/Library/Audio/Plug-Ins/VST3/Haba the Jut/`
- **AU:** `~/Library/Audio/Plug-Ins/Components/`
- **LV2:** `~/Library/Audio/Plug-Ins/LV2/`
- **Standalone:** `/Applications/Bulb Phaser.app`

### Windows (`x86_64`)

Extract `Bulb-Phaser-vX.Y.Z-windows-x86_64.zip` and right-click `install.bat` → **Run as administrator** (use `uninstall.bat` to remove).

Manual plugin folders:
- **VST3:** `C:\Program Files\Common Files\VST3\Haba the Jut\`
- **LV2:** `C:\Program Files\Common Files\LV2\`
- **Standalone:** `Standalone\Bulb Phaser.exe`

### Verifying Checksums

```bash
# Linux
sha256sum -c Bulb-Phaser-vX.Y.Z-linux-x86_64.sha256

# macOS
shasum -a 256 -c Bulb-Phaser-vX.Y.Z-macos-universal.sha256
```

```powershell
# Windows (PowerShell)
Get-FileHash .\Bulb-Phaser-vX.Y.Z-windows-x86_64.zip -Algorithm SHA256
Get-Content .\Bulb-Phaser-vX.Y.Z-windows-x86_64.sha256
```

## Building from Source

### CMake (Recommended, Cross-Platform)

Requirements:

- CMake 3.22+
- A C++17 compiler (GCC/Clang on Linux, Xcode/Clang on macOS, MSVC on Windows)
- JUCE 9 (fetched automatically via CMake `FetchContent`, or pass a local checkout via `-DJUCE_DIR=/path/to/JUCE`)

Configure and build (Release):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

The built plugins are written to `build/BulbPhaser_artefacts/Release/`. To automatically copy plugins to your plugin directories after building (including VST3 into `.../VST3/Haba the Jut/`), add `-DPLUGIN_COPY_AFTER_BUILD=ON`.

---

## Credits, Trademark Notice & Third-Party Libraries

Bulb Phaser is an independent open-source project. It is not affiliated with,
endorsed by, or sponsored by [Dunlop Manufacturing, Inc.](https://www.jimdunlop.com/)
or any other manufacturer of the original "Uni-Vibe".

"Uni-Vibe" is a registered trademark of [Dunlop Manufacturing, Inc.](https://www.jimdunlop.com/).
The name is used here solely to describe the classic effect whose lamp/LDR-based
modulation circuit inspired this project. No original schematics, firmware,
or proprietary materials were used.

All plugin source code in `Source/` was written specifically for **Bulb Phaser**, building upon the following open-source libraries and SDKs:

- **[JUCE Framework](https://juce.com/) ([GitHub](https://github.com/juce-framework/JUCE))**  
  Cross-platform C++ audio plugin and GUI framework by Raw Material Software Limited.  
  *License: GNU General Public License v3.0 (GPL-3.0) / JUCE Commercial License.*

- **[Steinberg VST3 Interface](https://www.steinberg.net/)**  
  VST is a registered trademark of Steinberg Media Technologies GmbH.

---

## License

Because this project uses the open-source edition of the **JUCE** framework, it is distributed under the **[GNU General Public License v3.0 (GPL-3.0)](LICENSE)**.

---

## Author

**Hagen Barz** – [hagenbarz.de](https://hagenbarz.de)
