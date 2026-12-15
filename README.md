Nexus

Nexus is an in-game overlay for Warcraft III 1.26. It has map and vision options, unit ESP, camera controls, and saved configs.

Compatibility

Nexus is made for the 32-bit version of Warcraft III 1.26. Other versions haven't been verified. You'll also need Windows, OpenGL, and .NET Framework 4 with WPF for the launcher.

The launcher asks for administrator rights and checks the game's OpenGL setting before every launch. It restores the setting if it is missing or disabled. If Warcraft III is already running and you see an OpenGL warning when you click Inject, close the game and relaunch it from Nexus.

Getting started

1. Build `NexusLauncher.exe` using the instructions below.
2. Open the launcher and click Launch Warcraft III. If it can't find the game, select `war3.exe` from your Warcraft III folder.
3. Turn on Automatic Injection, or wait for the game to load and click Inject.
4. Press Home in-game to open or close the menu.

The DLL is included in the launcher. The launcher extracts it to `%LOCALAPPDATA%\NexusWC3` when needed.

What's included

- Map features and fog of war options.
- Unit boxes, names, health bars, player colors, and off-screen hero arrows.
- Worker boxes disappear inside gold mines. To see worker counts, turn on **Enemy ESP** in **Extra**, then enable **Gold mine workers** under **Display**. Each active mine shows one total for your workers, allies and enemies, including workers returning gold. The **Allies** toggle only affects individual units.
- Camera distance controls.
- A Config tab to save and load your settings and hotkeys.

To set a hotkey, click its key button in the menu and press the key you want. Right-click the button to clear it. Some options are only available during a match.

Building from source

Download or clone the repo with the `imgui` and `minhook` folders. You'll need the 32-bit i686 WinLibs MinGW-w64 compiler. The build has been tested with GCC 16.2.0, UCRT, MCF and DWARF. You'll also need the .NET Framework compiler and WPF assemblies.

The compiler script looks for MinGW in `C:\mingw32` by default. You can use another location by setting `MINGW_DIR`. If the compiler is missing or is the 64-bit version, the script will show installation instructions.

Run this from the project folder:

```bat
compiler.bat
```

This creates `NexusLauncher.exe` with the DLL included. Temporary build files go into `%TEMP%` and are removed after the build.

Other commands:

```bat
compiler.bat dll
compiler.bat clean
```

`dll` builds a separate `Nexus.dll`. `clean` removes the launcher, the standalone DLL, and any old `build` folder.

Having trouble?

- If the overlay doesn't show up, check your game version, restart the game after opening the launcher, and press Home once the game has loaded.
- If the build can't replace an executable, close it and try again.
- Saved configs are in `Documents\NexusWC3`. Logs are in `Documents\NexusWC3\logs`.
- For an in-game issue, copy `Nexus.log` before restarting. The overlay starts a fresh log each time it loads. It records startup, rendering, match events and settings changes.
- For a launcher error, look for `NexusLauncher.log`. The launcher appends each error with a timestamp, so include the entry from when the problem happened.
- When reporting a problem, send the relevant log with your Warcraft III version, what you did and what went wrong. Remove private details such as your Windows username from file paths first.

License

Nexus uses the [MIT License](LICENSE). It includes [Dear ImGui](https://github.com/ocornut/imgui) and [MinHook](https://github.com/TsudaKageyu/minhook); their licenses are in [imgui/LICENSE.txt](imgui/LICENSE.txt) and [minhook/LICENSE.txt](minhook/LICENSE.txt).
