<p align="center">
  <img src="assets/icons/yamr-128.png" alt="yamr" width="128">
</p>

<h1 align="center">yamr</h1>

<p align="center"><b>Yet Another Markdown Reader: fast, light, cross-platform, and never surprising.</b></p>

<p align="center">
  <a href="https://github.com/cornish/yamr/actions/workflows/build.yml"><img src="https://github.com/cornish/yamr/actions/workflows/build.yml/badge.svg" alt="Build status"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-blue" alt="License: GPL-3.0"></a>
  <img src="https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white" alt="C++17">
  <img src="https://img.shields.io/badge/Qt-6-41CD52?logo=qt&logoColor=white" alt="Qt 6">
  <img src="https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20macOS-555" alt="Platforms: Windows, Linux, macOS">
</p>

The Markdown sibling of [yapr](https://github.com/cornish/yapr): a reader,
not an editor. Keep your editor on one side and yamr on the other, and
every save shows up rendered, right where you were reading.

yamr's contract with you:

- **Deterministic opening.** Every document opens the same way: rendered,
  at your default text size. No per-document mystery state.
- **Closed means closed.** Session state is written the moment a tab is
  opened or closed — never reconstructed from a snapshot at exit. If yamr
  didn't close properly, it asks before reopening the last tabs.
- **One file, one tab.** Opening (or linking to) an already-open file
  switches to its tab.
- **Single instance.** Double-clicking a `.md` file opens a tab in the
  existing window, not a new window.
- **No network unless you ask.** Local images are shown; remote images
  appear as their alt text (click to open in your browser). Opening a
  README never phones home. yamr goes online only to check for updates:
  when you pick ☰ → Check for Updates, or once a day at startup if you
  turn that on in Preferences.
- **Explicit memory, never spooky.** yamr remembers how far down each
  document you were (just that), and ☰ → Forget Reading Positions wipes it.

## Download

Get the latest build from [Releases](https://github.com/cornish/yamr/releases).

| Platform | File | Notes |
|---|---|---|
| Windows | `yamr-X.Y.Z-windows-x64-setup.exe` | Installs for your user (no admin needed), adds Start menu entry and "Open with" for Markdown files |
| Windows | `yamr-X.Y.Z-windows-x64-portable.zip` | Unzip anywhere and run `yamr.exe`; settings stay in a `data` folder beside it |
| Linux | `yamr-X.Y.Z-linux-x86_64.AppImage` | `chmod +x` it and run; works on any distro from Ubuntu 22.04-era onward |
| macOS | `yamr-X.Y.Z-macos.dmg` | Universal (Apple Silicon + Intel), macOS 13+; drag yamr to Applications |

The builds aren't code-signed yet, so the first launch needs one extra click:

- **Windows:** SmartScreen says "Windows protected your PC" → **More info** → **Run anyway**.
- **macOS:** right-click (or Control-click) yamr in Applications → **Open** → **Open**.
  Only needed once.

## Features

- GitHub-flavored Markdown via [md4c](https://github.com/mity/md4c): tables
  (with alignment), task lists, strikethrough, autolinks, fenced code, raw
  HTML, YAML front matter (shown as a muted block)
- Syntax highlighting in fenced code blocks for 300+ languages, in GitHub's
  light and dark colors (KSyntaxHighlighting, loaded only when a document
  has tagged code)
- GitHub alerts (`> [!NOTE]`, `[!TIP]`, `[!IMPORTANT]`, `[!WARNING]`,
  `[!CAUTION]`) as colored callouts
- Footnotes (`text[^1]` … `[^1]: the note`): numbered, linked down to the
  notes at the end and back up with ↩ (Alt+Left also returns). Each note is
  a single paragraph, which may wrap over several lines
- Local images including SVG, rendered sharp at the column width
- Wikilinks: `[[Note]]`, `[[Note#Heading]]`, `[[Note|label]]`, found by
  name beside the file, then anywhere in its Obsidian vault (the nearest
  folder above holding `.obsidian`) or in the folder open in the Files
  sidebar
- Right-click a code block to Copy Code, or a heading to Copy Link to
  Heading (`file.md#anchor`)
- Live reload that keeps your place: anchored to the heading you're
  reading, so edits above you don't throw you around
- A centered reading column that grows with the window; text size from
  Preferences, Ctrl+wheel / Ctrl+= / Ctrl+- to zoom a tab
- Sidebar with two tabs. It slides away to a thin strip at the left edge
  (« in its tab row, or F9) and back out (click the strip, or F9):
  - **Outline**, built from the headings, tracking where you are
  - **Files**: open a folder (Ctrl+Shift+O, drag one onto the window, or
    `yamr <folder>`) to browse its Markdown files as a tree, with a filter
    box (type, then Enter opens the first match). `.git`, `node_modules`,
    dot-folders and folders without Markdown are left out; the tree follows
    changes on disk; the open folder is restored with your session, and
    doubles as the wikilink search root
- Links behave: `#heading` scrolls (GitHub-style anchors, so README links
  work), `other.md#section` opens the file in a tab at that section, web
  links go to your browser, other files to their default app; hovering
  shows the target bottom-left
- Back/forward through in-document jumps (Alt+Left/Right or mouse side
  buttons)
- View Source (Ctrl+U) to see the raw Markdown, syntax-colored, at the
  same heading
- Edit (Ctrl+E or the pencil button) opens the file in your editor at the
  line you're reading. Pick the editor in Preferences: VS Code, Sublime
  Text, Notepad++ and others are presets, or give any command using
  `{file}` and `{line}`; left empty, the system's default app is used
- Find (Ctrl+F) with all matches highlighted, match count, F3/Shift+F3
- Dark mode (toolbar toggle or Ctrl+Shift+D; System/Light/Dark under
  ☰ → View → Theme); code blocks and tables are tinted from the theme
- Print (Ctrl+P) and Export as PDF (Ctrl+Shift+E), always in print-friendly
  light colors
- Tabs with drag-and-drop, Ctrl+Tab cycling, recent files, Reopen Closed
  Tab (Ctrl+Shift+T), tab context menu (copy path, open containing folder,
  edit, close others / to the right)
- Files are read into memory and closed, so yamr never locks a file your
  editor wants to rewrite
- A welcome dialog on first launch picks the theme, your editor and whether
  to check for updates; all three can be changed later
- Updates (☰ → Check for Updates): shows what's new in the latest release.
  The installed Windows version and the Linux AppImage update in one click
  (download, install, reopen with your tabs), after checking the download
  against the release's `SHA256SUMS.txt`; the portable zip and macOS open
  the download page. The startup check is off until you turn it on, in the
  welcome dialog on first launch or in Preferences

Not (yet) supported: math, Mermaid diagrams, footnotes with more than one
paragraph.

## Stack

- C++17 / Qt 6 Widgets — `QTextBrowser` renders; no web engine
- [md4c](https://github.com/mity/md4c) 0.6.0 (MIT), vendored in
  `third_party/md4c`, parses; `src/MarkdownRenderer.cpp` writes HTML shaped
  for Qt's rich-text engine
- [KSyntaxHighlighting](https://invent.kde.org/frameworks/syntax-highlighting)
  (LGPL, KDE Frameworks 6) highlights code blocks
- [Font Awesome Free](https://fontawesome.com) 7.3.1 icons (CC BY 4.0, by
  Fonticons, Inc.; see `assets/fa/LICENSE.txt`), tinted to the theme, so the
  toolbar looks the same on every platform
- CMake + Ninja

## Building

Requires Qt 6.10 or newer (Widgets, PrintSupport, Network, Svg), a C++17
compiler, and KSyntaxHighlighting 6.x. Configure with
`-DYAMR_SYNTAX_HIGHLIGHTING=OFF` to build without it (code blocks then
render uncolored, and Qt 6.8 is enough).

`scripts/build-kf6-deps.py` builds KSyntaxHighlighting (and KDE's
extra-cmake-modules) from checksum-pinned release tarballs into a prefix,
the same way on every platform; it needs Python 3 and perl.

### Windows (MSVC)

Use MSVC with Qt's official MSVC build, the same setup as yapr. Needs
Visual Studio 2022 or newer (Build Tools are enough), Python, perl (Git
for Windows' `usr\bin` has one; so does Strawberry Perl) and 7-Zip.
aqtinstall can't read Qt 6.11+'s Windows repository, so
`scripts/fetch-qt-windows.py` downloads Qt directly. From a "x64 Native
Tools" prompt:

```bat
pip install cmake ninja
python scripts\fetch-qt-windows.py 6.11.3 msvc2022_64 C:\Qt
python scripts\build-kf6-deps.py --qt C:\Qt\qt C:\kf6 -G Ninja
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=C:\Qt\qt;C:\kf6"
cmake --build build
```

`build\yamr.exe` needs `C:\Qt\qt\bin` and `C:\kf6\bin` on PATH to find
its DLLs; the packaged `dist\yamr\yamr.exe` (below) is self-contained.

### Linux

Most distros' packaged Qt is older than 6.8, so install Qt with
[aqtinstall](https://github.com/miurahr/aqtinstall), as CI does:

```sh
pip install aqtinstall
aqt install-qt linux desktop 6.11.3 linux_gcc_64 --outputdir ~/Qt
python3 scripts/build-kf6-deps.py --qt ~/Qt/6.11.3/gcc_64 ~/kf6 -G Ninja
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      "-DCMAKE_PREFIX_PATH=$HOME/Qt/6.11.3/gcc_64;$HOME/kf6"
cmake --build build
```

### macOS

```sh
brew install qt ninja
python3 scripts/build-kf6-deps.py --qt $(brew --prefix qt) ~/kf6 -G Ninja
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$HOME/kf6
cmake --build build
```

## Keyboard shortcuts

| Key | Action |
|---|---|
| Ctrl+O | Open file(s) |
| Ctrl+Shift+O | Open folder (Files sidebar) |
| Ctrl+P | Print |
| Ctrl+Shift+E | Export as PDF |
| Ctrl+W | Close tab |
| Ctrl+Shift+T | Reopen closed tab |
| Ctrl+Tab / Ctrl+Shift+Tab | Next / previous tab |
| Alt+Left / Alt+Right | Back / forward |
| F5 | Reload |
| F9 | Show or hide the sidebar (outline / files) |
| Ctrl+U | View source |
| Ctrl+E | Edit in your editor |
| F11 / Esc | Full screen / exit full screen |
| Ctrl+, | Preferences |
| Ctrl+C / Ctrl+A | Copy selection / select all |
| Ctrl+F | Find in document |
| F3 / Shift+F3 (Enter / Shift+Enter in the box) | Next / previous match |
| Ctrl+= / Ctrl+- / Ctrl+0 | Larger / smaller / default text size |
| Ctrl+Shift+D | Toggle light / dark theme |
| Ctrl+Q | Quit |

## Packaging

Each script packages an existing Release build from `build/` into `dist/`:

```sh
./scripts/package-windows.ps1 -QtDir C:\Qt\qt -Kf6Dir C:\kf6   # portable zip, plus setup.exe if Inno Setup 6 is installed
./scripts/package-linux.sh      # AppImage (set QMAKE to your Qt's qmake)
./scripts/package-macos.sh      # dmg (set MACDEPLOYQT to your Qt's macdeployqt)
```

To register a local build in Windows' "Open with" list for `.md` and
`.markdown` without the installer: `.\scripts\register-open-with.ps1`
(`-Unregister` to undo).

A file named `portable` next to the executable (the portable zip ships one)
keeps settings in a `data` folder beside it instead of the user profile.

## Icon

`assets/yamr-icon.svg` is the source. To regenerate the PNGs and `.ico`
with ImageMagick:

```sh
cd assets
magick -background none -density 192 yamr-icon.svg -resize 1024x1024 yamr-icon.png
for s in 16 24 32 48 64 128 256; do magick yamr-icon.png -resize ${s}x${s} icons/yamr-$s.png; done
magick icons/yamr-{16,24,32,48,64,128,256}.png yamr.ico
```

## Releasing

CI ([build.yml](.github/workflows/build.yml)) builds and packages all three
platforms on every push and pull request. To cut a release:

1. Bump `VERSION` in `CMakeLists.txt` and commit.
2. Tag and push: `git tag vX.Y.Z && git push origin vX.Y.Z`. The tag must
   match the CMake version, or CI fails before building anything.
3. CI creates a **draft** release with the installer, portable zip,
   AppImage, dmg, and `SHA256SUMS.txt` attached. Review the notes, then
   click **Publish**. Keep `SHA256SUMS.txt`: the in-app updater won't
   install a download that isn't listed in it.

## License

GPL-3.0, matching yapr. md4c is MIT-licensed (see
`third_party/md4c/LICENSE.md`).
