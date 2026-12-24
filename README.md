<p align="center"><img src="docs/logo.svg" width="112" alt=""></p>
<h1 align="center">Dilim</h1>
<p align="center">See what fills your Windows disks, and get careful suggestions for what can go.<br>
One 1.3 MB program. No background service, no telemetry, installer optional.</p>
<p align="center"><img src="docs/explore.png" width="860" alt="Folder tree and treemap of two disks side by side"></p>

*Dilim* is Turkish for "slice". All screenshots show invented demo data (`Dilim.exe --demo`).

## Download

Get it from the [latest release](https://github.com/ahmet4kadir/dilim/releases/latest). Windows 10 (1809) or later, 64-bit.

- **Dilim.exe** runs as it is, nothing to install.
- **Dilim-Setup.exe** adds a Start menu entry and an uninstaller, for your user only.

Neither file is signed, so SmartScreen may warn when you open it. GitHub Actions builds both from the source code here, and the release page lists their SHA-256 checksums.

## What it does

- **Scans several disks at the same time** and shows them side by side, drawn to one common scale, or together in one list. A scan can be cancelled at any moment.
- **Counts correctly.** Sizes are the space really taken on disk. Hard links are counted once, junctions and symbolic links are not followed, and OneDrive files that exist only in the cloud count as zero and are never downloaded.
- **Folder tree, treemap, largest files and file types**, with search and filters for disk, type, size and age.
- **Cleanup suggestions** for temporary files, app and shader caches, old downloads, duplicates, developer leftovers (`node_modules`, `bin`/`obj`, `target`, Unity `Library`, package caches, Docker), large files nobody opened for months, and games you stopped playing. Each one shows why it is listed, how much space it takes and how risky it is.
- **History.** Every disk scan is remembered on your PC, so you can compare two dates and see which folders grew.
- **Memory.** Shows which programs use your RAM, can ask one to close, and can take back memory that background programs are not using.
- **Drivers.** Lists devices that report a problem and the drivers installed by other companies, and asks Windows Update for newer ones when you click.
- **Moving to another disk.** Large files and folders can move to a disk with more room. Every byte is compared before the original goes.
- **Disk health.** Temperature, wear, hours and errors as the disk itself reports them, in plain words and without administrator rights.
- **Startup.** Shows what starts with Windows and how much memory it uses, and turns it off or on again.
- **Windows leftovers** such as `Windows.old` and downloaded updates are listed, but only Windows' own Disk Cleanup removes them.
- Folders you never want to see suggested can be excluded, and file lists and folder sizes can be saved as CSV.
- English and Turkish, light and dark. The window can be read and used with a screen reader.

| | |
|---|---|
| ![Overview](docs/overview.png) | ![Cleanup suggestions](docs/cleanup.png) |
| ![History](docs/history.png) | ![Dark theme](docs/dark.png) |
| ![Disk health](docs/health.png) | ![Startup programs](docs/startup.png) |
| ![Memory](docs/memory.png) | ![Drivers](docs/drivers.png) |

## Safety

Deleting files is the dangerous part, so it is the most restricted one.

- Nothing is ever deleted on its own. You select suggestions, read the full list and confirm.
- Files go to the Recycle Bin by default. If Windows would delete something permanently instead, for example because it is too large for the bin, Dilim leaves it alone and says so.
- Windows, Program Files, ProgramData, other users' profiles and system files are protected. The check runs when a suggestion is made and again right before deletion.
- Right before deletion each file must still have the size and date it had in the scan, and must not be reached through a link. For duplicates, the copy that stays must still exist.
- Installed programs and games are never deleted as files. Dilim opens the Steam uninstaller or the Windows apps page.
- The headline number on the overview only counts safe and low-risk suggestions. "Not used for two years" also describes a wedding video, so personal files are listed with a warning and never advertised as free space.

### Moving

1. The file or folder is copied to the other disk under a temporary name.
2. The copy is read back from the disk, not from memory, and compared with the original byte by byte.
3. The original must still be the same as before the copy. Only then does it go to the Recycle Bin, or away for good if you ticked that option.
4. For folders you can leave a link at the old place, so programs and shortcuts keep working.

If anything goes wrong before step 3, or you cancel, the copy is removed and the original is left as it was. Protected locations, OneDrive folders, cloud-only files, folders with links inside and targets without NTFS are refused. Steam games are moved by Steam itself; Dilim only opens the right page. A moved folder takes the permissions of its new place; special permissions set on the old one are not copied.

### Startup and disk health

Turning a startup program off uses the same switch as Task Manager. Nothing is uninstalled or removed from the list. Disk health is read only. "No problems reported" is what the disk says about itself and does not replace a backup.

## What the memory and driver pages do not promise

"RAM boosters" have a bad name for a reason. Windows already uses free memory as a file cache and gives it up when a program needs it, so a high number is not a problem in itself.

- The page says whether memory is really short. If it is not, it tells you that freeing more will not make the PC faster.
- *Free memory* asks Windows to take unused pages from background programs. Nothing is closed, but a program may stutter when you return to it. The program you used last, Windows itself and other users' programs are left alone. As administrator it also empties the file cache.
- The result is measured 1.5 seconds later, after programs have taken back what they need. If nothing was gained, it says so.
- *Close* does the same as the X button of a window, after you confirm. A program is never killed, so it can still ask you to save.
- Nothing runs automatically or on a schedule.

Driver updaters are another category full of junk, so Dilim does not download or install drivers. An old date is not treated as a fault. The only online source is Windows Update, and for NVIDIA, AMD and Intel there is a link to the maker's own page. Windows Update sometimes offers a driver that is not newer than the installed one, so compare the versions first.

## Network

The one feature that goes online is the *Ask Windows Update* button on the Drivers page. Windows itself makes that request. Links open in your browser. Nothing else connects to anything.

## How it guesses when something was last used

Windows does not keep one reliable "last used" date, so Dilim combines several sources and says how sure it is.

| Source | Used for |
|---|---|
| Steam play dates | Games |
| UserAssist, BAM (administrators only) and running programs | Programs |
| Recent items | Documents |
| Last access date | Files, only if the disk turns out to be keeping it up to date |
| Creation and modification date | Fallback |

**High** confidence means a direct record. **Medium** means the access date or a single indirect record. **Low** means only the modification date is known. If most files in a folder were read within the same few minutes, a backup or virus scanner did that, and the access dates there are ignored.

## Footprint

Being small was a requirement. Measured on a Windows 11 desktop with a 1 TB system disk and a 1 TB data disk, about 3 million files and folders together:

| | |
|---|---|
| Program size | 1,256 KB, one file, no runtime to install |
| Open and idle, before a scan | 21 to 25 MB private memory, 0 % CPU |
| Memory page open, refreshing every 2 seconds | 25 MB private memory, under 1 % of one core |
| Both disks scanned and analysed | 192 MB private memory (peak 208 MB), 0 % CPU when idle |
| Scanning both disks, default gentle mode | 44 to 76 s in two runs, about 80 s of CPU time, lowest priority on three threads |
| Same scan with a cold file cache | about 96 s |
| Reading the NTFS file table as administrator | 1.84 million entries in 15 s with 1.6 s of CPU time, on a GitHub Actions machine |

The scan numbers and the Memory page were measured before disk health, moving and startup were added. The two runs were measured with a warm file cache. Except for the last row, everything is the normal folder scan without administrator rights.

### Why C++ and Direct2D

The first plan was C# with WPF. A self-contained WPF program is roughly 70 to 150 MB and starts at around 100 MB of memory before it has scanned anything; those two numbers are estimates, not measurements. Electron or WebView would cost more. C++ with plain Win32 and Direct2D needs nothing that Windows does not already have.

- A file or folder takes a 32-byte record plus its name, about 53 bytes in total on the disks above. Names are pooled and paths are built only when shown.
- Lists draw only the visible rows, and the treemap is drawn once into a bitmap.
- The window draws only when something happens. There is no timer while idle, except on the Memory page, which refreshes every two seconds while it is open.
- Direct2D runs in software mode on purpose: loading a graphics driver would cost more memory than the whole program.

The price is a custom-drawn interface, so Dilim has to describe its window to screen readers itself (UI Automation). That code only starts when a screen reader asks.

## How scanning works

Without administrator rights, folders are listed with `GetFileInformationByHandleEx`, which returns names, sizes, dates and file ids in large batches. With administrator rights, Dilim reads the NTFS master file table directly, which is faster and also sees folders you have no access to. The volume is opened read-only, every offset is checked, and if anything looks wrong it falls back to the folder scan.

```
src/core      Tree, treemap, NTFS parser, protection, usage, cleanup, disk health, startup, memory and driver rules. No Windows calls, fully unit tested.
src/platform  Scanners, usage records, duplicates, deletion, moving, disk health, startup, processes, drivers, settings and history.
src/app       Window, drawing, pages, screen reader support, demo data.
tools         Command-line scanner, window tests and measurement scripts.
packaging     The optional installer.
tests         doctest suites. Deletion and move tests only touch folders they create themselves.
```

## Build

You need Visual Studio 2022 or its Build Tools with the C++ workload. In an *x64 Native Tools* prompt:

```
cmake --preset release
cmake --build --preset release
ctest --preset release
```

The program is `build\release\Dilim.exe`. GitHub Actions builds and tests every push and also compares the MFT reader with the folder scan on a real NTFS volume, moves files between two disks, and uses the window through the same interface as a screen reader.

The installer is optional and built with [Inno Setup 6](https://jrsoftware.org/isinfo.php): `iscc /DExe=%CD%\build\release\Dilim.exe packaging\dilim.iss`. It installs for the current user, without administrator rights. Uninstalling asks before it removes settings and history.

Useful while developing:

| | |
|---|---|
| `Dilim.exe --demo` | Invented disks. Deleting is only simulated. |
| `Dilim.exe --scan D:\Folder` | Scans one folder at start |
| `dilim-cli.exe --suggest C:\` | Prints suggestions without changing anything |
| `dilim-cli.exe --health`, `--startup`, `--memory` or `--drivers` | Prints what those pages show |
| `DILIM_SANDBOX=<folder>` | Refuses to delete or move anything outside this folder, to trim or close other programs, and to change startup programs |
| `DILIM_DATA=<folder>` | Keeps settings and history somewhere else |

## Limitations

- Right-click menus need a mouse. The treemap is not described to screen readers; the folder tree next to it shows the same data.
- Some USB enclosures and RAID controllers hide the health data of a disk.
- The Startup page does not list scheduled tasks or services.
- Without administrator rights, folders you may not open are missing from the totals. They are marked in the tree.
- Alternate data streams are not counted by the folder scan.
- Finding duplicates reads file contents and can take a while on large disks. It only runs when you ask.
- The program and the installer are not signed, so SmartScreen may warn about a downloaded copy.

## License

[MIT](LICENSE)
