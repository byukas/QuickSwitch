# Quick Switch

Use the folder you already have open in **Total Commander** or **File Explorer** in a Windows **Open**, **Save As**, or **Browse For Folder** dialog.

For example, when a browser asks where to save a download, switch to Total Commander, open the destination folder, and switch back. The dialog follows you and keeps the filename you typed. Press **Save** when you're ready.

[Download v1.3.0](https://github.com/byukas/QuickSwitch/releases/tag/v1.3.0) · [Инструкция на русском](README.ru.md)

## Choose one version

Both versions run on Windows 10 or 11 x64. Menus and diagnostics are available in English and Russian. Quick Switch uses Russian on Russian-language Windows and English elsewhere.

| Download | Choose this if you want… |
| --- | --- |
| [QuickSwitch.exe](https://github.com/byukas/QuickSwitch/releases/download/v1.3.0/QuickSwitch.exe) | A portable app with a tray menu. No installer or AutoHotkey required. |
| [Flow Launcher plugin (ZIP)](https://github.com/byukas/QuickSwitch/releases/download/v1.3.0/Flow.Launcher.Plugin.QuickSwitch-1.3.0.zip) | The same folder switching inside Flow Launcher 2.1.4 x64, with no extra tray icon or standalone process. |

For the standalone version, run `QuickSwitch.exe`. Click the folder icon in the system tray to toggle automatic switching, inspect recent events, or exit. The app does not add itself to Windows startup.

To change languages, open **Language** in the tray menu. The app saves your choice in `QuickSwitch.ini` beside the EXE. If that folder is read-only, the change lasts until you exit.

### Install the Flow Launcher plugin

1. Exit the standalone app if it is running. The plugin waits while the EXE is active.
2. Create a folder named `Quick Switch-1.3.0` in Flow's user plugins directory. For portable Flow Launcher 2.1.4, this is `app-2.1.4\UserData\Plugins`. A standard installation normally uses `%APPDATA%\FlowLauncher\Plugins`.
3. Extract the plugin ZIP into the new folder. It should contain `plugin.json`, `switch.ico`, `Flow.Launcher.Plugin.QuickSwitch.dll`, and `QuickSwitch.Native.dll` directly inside it.
4. Restart Flow Launcher and type `qs` to check the plugin.

Use the plugin ZIP in the table above. GitHub's **Source code** archives are for building the project.

## Switch folders

- **Automatically** — Leave a file dialog open, switch to your file manager, choose a folder, and return to the same dialog. You can use **Alt+Tab** or the mouse. Opening a new dialog leaves its starting folder alone.
- **Manually** — Press **Ctrl+G** in a supported dialog to use the last active file manager. If you haven't switched to one yet, Quick Switch looks for the topmost visible file manager window.
- **In a folder tree** — Quick Switch expands **This PC** and selects the destination. You decide whether to press **OK** or **Cancel**.

**Locked Total Commander tabs.** Quick Switch asks Total Commander for the current source path with the `SP` query over `WM_COPYDATA`. If a locked tab allows navigation into subfolders, the dialog follows the current subfolder. The active panel determines which path is used. Quick Switch leaves tabs, configuration files, and the clipboard alone.

### Flow commands

<img width="682" height="362" alt="image" src="https://github.com/user-attachments/assets/86c4aea6-9b5b-4c6b-85c1-66e24e8a22a0" />

Type a command in Flow Launcher and select the result. The plugin remembers your preferred mode across restarts.

| Command | Action |
| --- | --- |
| `qs` | Open the Quick Switch menu. |
| `qs jump` | Open Flow from a file dialog, run this command, and return to the dialog to jump once. |
| `qs manual` | Turn off automatic switching and keep **Ctrl+G** available. |
| `qs auto` | Enable both automatic switching and **Ctrl+G**. |
| `qs lang` | Choose English, Russian, or the Windows default. Use `qs lang en` or `qs lang ru` directly. |
| `qs log` | Show the last 20 events, newest first. |

## Compatibility and troubleshooting

- Use standard Windows file dialogs with an address bar or a shell folder tree. Custom dialogs may not work. Keep the file manager, the target application, and Quick Switch or Flow at the same privilege level.
- Choose an accessible file system folder. Archive contents, FTP, virtual locations, and Total Commander file system plugins are unsupported. Slow network requests can time out.
- Folder trees need a drive letter and a visible route under **This PC**. Direct UNC paths are unsupported in tree dialogs. Selecting another node or switching away interrupts the operation.
- Automatic switching skips an address you're editing. Use **Ctrl+G** to replace it explicitly. If the shortcut is unavailable, check whether another application uses it.
- For diagnostics, select **Diagnostics…** in the tray menu or run `qs log`. The in-memory history contains timestamps and fixed status messages. It omits paths, filenames, and window titles. A message that the address was sent does not guarantee that the target app finished navigating.

## Build and test

Use PowerShell 7 on x64 Windows with MinGW-w64 `g++` and `windres` on PATH. The plugin build uses Roslyn from PowerShell and the assemblies that ship with Flow Launcher 2.1.4. Set `$flow` to the directory containing `Flow.Launcher.Plugin.dll`.

```powershell
# Portable app and Windows dialog tests
.\build.ps1 -Test

# Flow plugin and package tests
$flow = 'C:\path\to\FlowLauncher\app-2.1.4'
.\flow\build.ps1 -FlowDir $flow
.\flow\test.ps1 -FlowDir $flow
```

Close any running copies of Quick Switch before testing. The Windows tests use isolated desktops with real system dialogs and simulated manager responses and focus events. The folder tests check the path returned by their own child processes. The Flow test extracts the ZIP into a temporary project folder and loads it with Flow's plugin loader. It does not install the plugin.
