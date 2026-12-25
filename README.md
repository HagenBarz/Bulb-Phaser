# Bulb Phaser

![Bulb Phaser User Interface](screenshot.png)

---

An open-source phaser that tries to mimic the character of the classic
Uni-Vibe – including the incandescent lamp's thermal lag, the asymmetric
LDR response, and four all-pass stages – without relying on a digital LFO.

## Formats

- VST3 (Linux, macOS, Windows)
- LV2 (Linux, macOS, Windows)
- AU (macOS)
- Standalone (Linux, macOS, Windows)

## Building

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

The built plugins are written to `build/BulbPhaser_artefacts/Release/`. To automatically copy plugins to your user plugin directory after building, add `-DBULBPHASER_COPY_PLUGIN_AFTER_BUILD=ON`.

### Projucer Makefile (Linux)

```bash
cd Builds/LinuxMakefile
make
```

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

Because this project uses the open-source edition of the **JUCE** framework,
it is distributed under the **[GNU General Public License v3.0 (GPL-3.0)](https://www.gnu.org/licenses/gpl-3.0.html)**.

---

## Author

**Hagen Barz** – [hagenbarz.de](https://hagenbarz.de)
