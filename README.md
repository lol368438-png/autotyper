# AutoTyper Pro (v2)

A Windows GUI auto-typer written in pure C (Win32) that types the contents of a file (or an entire folder of files) into a target window at a controllable speed.

It supports two workflows:
- **Single File**: load one file, preview it, then auto-type it into the currently focused app.
- **Entire Folder**: scan a folder (optionally including subfolders) and type each file in sequence. Optionally, it can **create matching output files and type directly into Visual Studio Code**.

## Features

- **Modern Win32 UI** (dark theme) with status text, activity log, progress bars, and speed/time info.
- **Speed control (WPM)** with live conversion to **ms/keystroke**.
- **Estimated time** display (and time remaining updates while typing).
- **Single File mode**
  - Standard Windows “Open File” dialog.
  - Preview of the first ~900 characters.
- **Folder mode**
  - Modern Vista-style folder picker (`IFileOpenDialog` with `FOS_PICKFOLDERS`).
  - Scans **all file types** (no extension filter).
  - Optional **Include subfolders** recursion.
  - Queue list showing relative file paths.
- **VS Code mode (folder workflow)**
  - Creates output files **once** (mirrors source folder structure + file names).
  - Opens each output file in VS Code and brings VS Code to the foreground reliably.
  - Sends **Ctrl+Home** before typing and **Ctrl+S** after each file.
  - Uses `AttachThreadInput` to improve focus reliability.
- **Unicode typing** via `SendInput` (handles newlines and tabs).

## Requirements

- **Windows** (Vista+ recommended; the folder picker uses Vista-era COM APIs).
- Input files are read as **UTF-8** when possible (with a fallback to the system ANSI codepage).
- For **VS Code mode**:
  - Visual Studio Code installed.
  - Ideally the `code` command is available in PATH (the app also tries a common `Code.exe` install path as a fallback).

## Build

This is a Windows subsystem GUI app (no console window).

### MinGW / MSYS2

From the project folder:

```powershell
gcc project.c -o AutoTyperPro.exe -mwindows -luser32 -lcomdlg32 -lcomctl32 -lshell32 -lshlwapi -lole32
```

### MSVC (Developer Command Prompt)

```powershell
cl project.c /O2 /link user32.lib comdlg32.lib comctl32.lib shell32.lib shlwapi.lib ole32.lib /subsystem:windows
```

## Run

- If you already have a compiled binary in the folder (for example `prov2.exe`), you can run it directly.
- Or run the executable you built (for example `AutoTyperPro.exe`).

## How to use

1. Launch the app.
2. Choose **Single File** or **Entire Folder**.
3. Click **Browse** and select the source file/folder.

### Single File

1. Select a file.
2. Set **Words per minute (WPM)**.
3. Click **START TYPING**.
4. You get a short countdown to switch focus to the target window (browser editor, text field, etc.).

### Entire Folder

1. Select a folder.
2. (Optional) Check **Include subfolders**.
3. (Optional) Check **Create & type in VS Code**.
   - When enabled, you must choose an **Output Folder**.
   - The app mirrors the folder structure and types each file into its matching output file in VS Code.
4. Set WPM and click **START TYPING**.

## Notes / safety

- This tool **sends real keyboard input** to whichever window is focused.
  - Close chat apps / terminals / password fields.
  - Be ready to stop the session if focus changes unexpectedly.
- Folder mode queues **everything** it finds (all extensions). That’s intentional, but it also means you should avoid selecting folders containing binaries (e.g., `.exe`, images, archives) unless you truly want them typed.
- VS Code mode focuses VS Code automatically; non–VS Code workflows rely on **your focused window** after the countdown.
- If you reuse the same output folder and files already exist, the app will open them and type from the start of the file (for clean output, use an empty output folder).

## Troubleshooting

- **VS Code doesn’t open / focus**
  - Ensure VS Code is installed.
  - Make sure the `code` command works in a terminal (`code --version`). On Windows this is usually enabled by the VS Code installer “Add to PATH” option.
- **Garbled characters**
  - Save your source files as UTF-8 when possible.
- **Typing goes to the wrong window**
  - Start again and carefully switch to the target window during the countdown.
  - Keep unnecessary windows minimized while running.
