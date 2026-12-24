<p align="center"><img src="docs/logo.svg" width="112" alt=""></p>
<h1 align="center">Dilim</h1>
<p align="center">See what fills your Windows disks, and get careful suggestions for what can go.<br>
One 911 KB program. No installer, no background service, no network access.</p>
<p align="center"><img src="docs/explore.png" width="860" alt="Folder tree and treemap of two disks side by side"></p>

*Dilim* is Turkish for "slice". All screenshots show invented demo data (`Dilim.exe --demo`).

## What it does

- **Scans several disks at the same time** and shows them side by side, drawn to one common scale, or together in one list. A scan can be cancelled at any moment.
- **Counts correctly.** Sizes are the space really taken on disk. Hard links are counted once, junctions and symbolic links are not followed, and OneDrive files that exist only in the cloud count as zero and are never downloaded.
- **Folder tree, treemap, largest files and file types**, with search and filters for disk, type, size and age.
- **Cleanup suggestions** for temporary files, app and shader caches, old downloads, duplicates, developer leftovers (`node_modules`, `bin`/`obj`, `target`, Unity `Library`, package caches, Docker), large files nobody opened for months, and games you stopped playing. Each one shows why it is listed, how much space it takes and how risky it is.
- **History.** Every disk scan is remembered on your PC, so you can compare two dates and see which folders grew.
- English and Turkish, light and dark.

| | |
|---|---|
| ![Overview](docs/overview.png) | ![Cleanup suggestions](docs/cleanup.png) |
| ![History](docs/history.png) | ![Dark theme](docs/dark.png) |

## Safety

Deleting files is the dangerous part, so it is the most restricted one.

- Nothing is ever deleted on its own. You select suggestions, read the full list and confirm.
- Files go to the Recycle Bin by default. If Windows would delete something permanently instead, for example because it is too large for the bin, Dilim leaves it alone and says so.
- Windows, Program Files, ProgramData, other users' profiles and system files are protected. The check runs when a suggestion is made and again right before deletion.
- Right before deletion each file must still have the size and date it had in the scan, and must not be reached through a link. For duplicates, the copy that stays must still exist.
- Installed programs and games are never deleted as files. Dilim opens the Steam uninstaller or the Windows apps page.
- The headline number on the overview only counts safe and low-risk suggestions. "Not used for two years" also describes a wedding video, so personal files are listed with a warning and never advertised as free space.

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
| Program size | 911 KB, one file, no runtime to install |
| Open and idle, before a scan | 20 MB private memory, 0 % CPU |
| Both disks scanned and analysed | 192 MB private memory (peak 208 MB), 0 % CPU when idle |
| Scanning both disks, default gentle mode | 44 to 76 s in two runs, about 80 s of CPU time, lowest priority on three threads |
| Same scan with a cold file cache | about 96 s |
| Reading the NTFS file table as administrator | 1.84 million entries in 15 s with 1.6 s of CPU time, on a GitHub Actions machine |

The two runs were measured with a warm file cache. Except for the last row, everything is the normal folder scan without administrator rights.

### Why C++ and Direct2D

The first plan was C# with WPF. A self-contained WPF program is roughly 70 to 150 MB and starts at around 100 MB of memory before it has scanned anything; those two numbers are estimates, not measurements. Electron or WebView would cost more. C++ with plain Win32 and Direct2D needs nothing that Windows does not already have.

- A file or folder takes a 32-byte record plus its name, about 53 bytes in total on the disks above. Names are pooled and paths are built only when shown.
- Lists draw only the visible rows, and the treemap is drawn once into a bitmap.
- The window draws only when something happens. There is no timer while idle.
- Direct2D runs in software mode on purpose: loading a graphics driver would cost more memory than the whole program.

The price is a custom-drawn interface. See the limitations below.

## How scanning works

Without administrator rights, folders are listed with `GetFileInformationByHandleEx`, which returns names, sizes, dates and file ids in large batches. With administrator rights, Dilim reads the NTFS master file table directly, which is faster and also sees folders you have no access to. The volume is opened read-only, every offset is checked, and if anything looks wrong it falls back to the folder scan.

```
src/core      Tree, treemap, NTFS parser, protection, usage and cleanup rules. No Windows calls, fully unit tested.
src/platform  Scanners, usage records, duplicates, deletion, settings and history.
src/app       Window, drawing, pages, demo data.
tools         Command-line scanner and measurement scripts.
tests         doctest suites. Deletion tests only touch folders they create themselves.
```

## Build

You need Visual Studio 2022 or its Build Tools with the C++ workload. In an *x64 Native Tools* prompt:

```
cmake --preset release
cmake --build --preset release
ctest --preset release
```

The program is `build\release\Dilim.exe`. GitHub Actions builds and tests every push and also compares the MFT reader with the folder scan on a real NTFS volume.

Useful while developing:

| | |
|---|---|
| `Dilim.exe --demo` | Invented disks. Deleting is only simulated. |
| `Dilim.exe --scan D:\Folder` | Scans one folder at start |
| `dilim-cli.exe --suggest C:\` | Prints suggestions without changing anything |
| `DILIM_SANDBOX=<folder>` | Refuses to delete anything outside this folder |
| `DILIM_DATA=<folder>` | Keeps settings and history somewhere else |

## Limitations

- The interface is drawn by the program itself, so screen readers cannot read it yet.
- Without administrator rights, folders you may not open are missing from the totals. They are marked in the tree.
- Alternate data streams are not counted by the folder scan.
- Finding duplicates reads file contents and can take a while on large disks. It only runs when you ask.
- The program is not signed, so SmartScreen may warn about a downloaded copy.

## License

[MIT](LICENSE)
