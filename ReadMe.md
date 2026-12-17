# ![NanaZip](Assets/NanaZip.png) NanaZip Rev

> [!WARNING]
> **NanaZip Rev is an unofficial community fork.** It is not affiliated with, endorsed by, or supported by Kenji Mouri or the M2Team organization. It is built from the NanaZip source code, which is in turn derived from the source code of 7-Zip. The 7-Zip derived parts are credited in [License.md](License.md), and the complete upstream documentation is preserved verbatim in the [upstream ReadMe](#upstream-readme) at the end of this file.

[![GitHub Actions Build Status](https://github.com/kaixinol/NanaZipRev/actions/workflows/BuildBinaries.yml/badge.svg?branch=nanazip-rev&event=push)](https://github.com/kaixinol/NanaZipRev/actions/workflows/BuildBinaries.yml?query=event%3Apush+branch%3Ananazip-rev)
[![Latest Version](https://img.shields.io/github/v/release/kaixinol/NanaZipRev?display_name=release&sort=date&color=%23a4a61d)](https://github.com/kaixinol/NanaZipRev/releases/latest)
[![Total Downloads](https://img.shields.io/github/downloads/kaixinol/NanaZipRev/total)](https://github.com/kaixinol/NanaZipRev/releases)

![ContextMenu](Documents/ContextMenu.png)
![MainWindowLightMode](Documents/MainWindowLightMode.png)
![MainWindowDarkMode](Documents/MainWindowDarkMode.png)

NanaZip Rev is a fork of NanaZip, an open source file archiver intended for the modern Windows experience. The fork tracks upstream and adds the changes listed below on top of it. Everything upstream NanaZip does, this fork does too, so read the [upstream ReadMe](#upstream-readme) for the full feature list, the system requirements, and the other installation methods.

> [!NOTE]
> This fork focuses on UX and UI fixes. Algorithm updates may lag, and several updates to the same algorithm may be squashed into one: most users care more about the interface than about marginal codec gains. Security fixes are the exception. Given the upstream maintainers' attitude, the fork does not generally make active contributions to upstream, least of all new features.

## Installation

Install:

```powershell
irm https://raw.githubusercontent.com/kaixinol/NanaZipRev/refs/heads/nanazip-rev/Install.ps1 | iex
```

Uninstall:

```powershell
& ([scriptblock]::Create((irm https://raw.githubusercontent.com/kaixinol/NanaZipRev/refs/heads/nanazip-rev/Install.ps1))) -Uninstall
```

## What this fork adds

<details>

- A password vault for encrypted archives:
  - Passwords are matched to an archive by a fingerprint of its content, so moving or renaming the archive keeps the match.
  - Windows Hello unlocks the vault; until it re-locks, passwords are revealed and filled without another prompt. The re-lock happens 15 minutes after unlocking or 5 minutes after the last action in the vault window, whichever comes first; both timers are configurable and either can be turned off.
  - The archive password dialog offers the stored passwords, and fills the matching one silently while the vault is unlocked.
  - Both File Managers show a vault button on the toolbar while the vault is on; it lists, edits, deletes and copies entries, and a copied password leaves the clipboard after 30 seconds by default. The Classic File Manager also keeps its Tools menu entry either way, because it is how a vault that is off gets turned back on.
  - The vault is off by default, and the settings page of either File Manager turns it on.
- A theme selector offering *Follow the system*, *Always light*, and *Always dark*, stored per user and applied live to the windows that are already open, including the hosted XAML islands.
- A code page submenu on the archive file list, which re-decodes entry names stored in a legacy encoding on demand. The choice is remembered per archive, survives navigating between folders, applies to the archive comment as well, and is dimmed where no code page applies.
- A *Show human-readable file sizes* setting, which formats file sizes with the IEC binary prefixes instead of an exact byte count, in the file list and the status bar. It is off by default. ([M2Team#1007](https://github.com/M2Team/NanaZip/pull/1007), Rejected)
- A less redundant status bar: the focused item's size is no longer shown next to the selection total. (See issue [M2Team#1055](https://github.com/M2Team/NanaZip/issues/1055))
- A language selector on the settings page of the Modern File Manager, which offers the languages the modern experience library was built with, and applies the choice without closing the Options sheet. ([M2Team#1006](https://github.com/M2Team/NanaZip/pull/1006))
- Automatic tar handling for single-stream formats such as gzip, bzip2 and xz, which hold exactly one item:
  - *Wrap in a tar for single-stream formats* offers those formats in the compress dialog when creating a new archive from a multi-file selection or a folder, and collects the selection into a tar before compressing it. The archive is named `name.tar.gz` and keeps the name you chose instead of the first file's. The console honors the same switch. (See issue [M2Team#138](https://github.com/M2Team/NanaZip/issues/138))
  - *Buffer the tar in memory* is off by default, so the tar is collected in a temporary file. Turning it on keeps the tar in memory up to a quarter of the available physical memory, which is faster but competes with the compressor for the same memory.
  - *Open the tar inside a single-stream archive* drills into the tar when such an archive holds one, so the panel lists the files instead of a single entry. Going up then leaves the archive at once, and the address bar shows the archive rather than the tar. (See issue [M2Team#77](https://github.com/M2Team/NanaZip/issues/77); related: [M2Team#844](https://github.com/M2Team/NanaZip/pull/844))
  - All three switches are off by default, and the settings page of either File Manager turns them on.
- A prompt when the target archive already exists, offering *Overwrite*, *Add to the existing archive*, or cancel. *Overwrite* builds the new archive in a temporary file and replaces the old one only after success, so the old archive's password is never asked for; *Add to the existing archive* reopens the full compress dialog so you can supply the existing archive's password, then takes the incremental update path. The console and scripted runs never prompt and keep the current behavior. (See issues [M2Team#1024](https://github.com/M2Team/NanaZip/issues/1024) and [M2Team#842](https://github.com/M2Team/NanaZip/issues/842))
  - When the existing archive is encrypted, the prompt says so: *Add to the existing archive* needs its password, *Overwrite* does not.
  - When the existing archive cannot be opened on the second pass, such as with a wrong password or a corrupt archive, the error names that cause and the archive instead of reporting *The parameter is incorrect.*
- A warning when a compression method the upstream 7-Zip has no built-in support for, such as a 7-Zip ZS one, is selected for the 7z format, because upstream 7-Zip and most other archive software cannot read those archives.
- Changing the compression level keeps the currently selected compression method instead of resetting it to the format default. (See issue [M2Team#1033](https://github.com/M2Team/NanaZip/issues/1033))
- A *Skip already-compressed files* option in the 7z and Zip compress dialog stores files matching known already-compressed media and compressed-stream extensions without another compression pass; files at least 1 MiB large outside the editable extension list are sampled at the head, 25%, 50%, 75% and tail positions and stored when the samples are nearly incompressible. The option and extension list are persisted, and the option defaults to off. (See issues [M2Team#303](https://github.com/M2Team/NanaZip/issues/303) and [M2Team#691](https://github.com/M2Team/NanaZip/issues/691))
- Static labels beside disabled compression options stay enabled, avoiding the embossed or doubled text appearance of classic disabled controls on dark backgrounds. (See issue [M2Team#1056](https://github.com/M2Team/NanaZip/issues/1056))
- A <kbd>Ctrl</kbd>+<kbd>W</kbd> shortcut for closing the File Manager window. ([M2Team#1005](https://github.com/M2Team/NanaZip/pull/1005))
- Mouse back and forward navigation in the File Manager, driven by the thumb buttons.
- A sort direction arrow on the column the file list is sorted by, redrawn whenever the column, the direction or the visible columns change. ([M2Team#1026](https://github.com/M2Team/NanaZip/pull/1026))
- A denser path tree in the Modern File Manager, whose rows no longer inherit a minimum height meant for a full icon and label. ([M2Team#1025](https://github.com/M2Team/NanaZip/pull/1025))
- An extract dialog with:
  - Free space remaining on the target volume.
  - An *Open* button that reveals the extraction result.
  - A *Filename* button that fills the archive name into the destination path.
  - An *After extraction completes successfully* group with options to:
    - Open the output folder, an option already provided by upstream and only grouped with the fork's after-extraction options here.
    - Move the source archives to the Recycle Bin after successful extraction. (Related: [M2Team#952](https://github.com/M2Team/NanaZip/pull/952))
    - Close the File Manager that started the extraction.
  - Archives that cannot be moved are reported instead of being erased.
- A percentage beside the progress bar, redrawn only when the value changes.
- The taskbar button flashes when an archive finishes opening in the background, instead of the window raising itself.
- A fix for a rejected password on an encrypted archive being handed to the shell, which relaunched NanaZip or asked which app to use. The password is asked for again in the same window, and the vault does not refill the one that was rejected.
- A fix for file names vanishing from the file list of an archive whose entry names are encrypted, while the password prompt is open. ([M2Team#1040](https://github.com/M2Team/NanaZip/pull/1040))
- A fix for the File Manager falling behind other applications after the archive password dialog is cancelled: the dialog hands the foreground back to the main window while it is still being destroyed. (See issue [M2Team#1039](https://github.com/M2Team/NanaZip/issues/1039))
- Closing a File Manager window cancels an archive password prompt still running on a worker thread and pumps the worker shutdown messages, so the prompt does not remain frozen after the main window is gone and the process does not stay resident. (See issue [M2Team#1037](https://github.com/M2Team/NanaZip/issues/1037))
</details>

## Why NanaZip Rev is not available on the Microsoft Store

<details open>

NanaZip Rev is distributed as an MSIX package signed with a locally trusted self-signed certificate rather than through the Microsoft Store. Although the upstream NanaZip project permits forks to use the same icon, Microsoft Store rejected the submission because the icon was too similar to NanaZip's. Microsoft's extensive submission and certification requirements would also add significant complexity and maintenance overhead for this community fork, making independent, locally signed distribution the more practical approach.

</details>

## Package identity

The fork ships under its own package identity, so it is a different package from the one upstream NanaZip installs.

| Field | Value |
| --- | --- |
| Package/Identity/Name | `Kaesinol.NanaZipRev` |
| Package/Identity/Publisher | `CN=23EBD860-A383-4AEA-836A-B041352C93FF` |
| PublisherDisplayName | `Kaesinol` |
| Package Family Name | `Kaesinol.NanaZipRev_ebdn1z678t2d0` |

Because the identity differs, this package and the upstream package can both be installed side by side. They still compete for the same shell registrations, though, so only one of them owns the File Explorer context menu, the file associations, and the `NanaZip.exe`, `NanaZipC.exe`, and `NanaZipG.exe` execution aliases at a time. Installing this fork over upstream replaces those registrations rather than adding to them.

Settings are kept under `HKEY_CURRENT_USER\Software\NanaZipRev` rather than `HKEY_CURRENT_USER\Software\NanaZip`, so the two installations never read each other's settings and an upgrade from upstream does not carry them over.

## Version numbering

A fork release is labelled `<upstream version>+Rev<MMDDYYYY>`. The two halves mean different things:

- Before the `+` is the upstream NanaZip version the release is built on. It moves only when the fork syncs to a new upstream version, so it says which NanaZip you are getting, not how recent the fork's own work is.
- After the `+` is `Rev` followed by the fork's release date as month, day and year. This is the fork's own version identifier: it is what advances from one fork release to the next, and what to compare when checking whether you have the latest. Two releases built on the same upstream version are still told apart by it.

The `+Rev` suffix lives on the GitHub release and its tag only. The MSIX package itself carries the four-part numeric version Windows requires, which is the part before the `+`; [Versioning](Documents/Versioning.md) describes how that number is formed.

## Documents

- [Upstream Synchronization Status](Documents/UpstreamSynchronization.md)
- [Contributing Guide](CONTRIBUTING.md)
- [Code of Conduct](CODE_OF_CONDUCT.md)
- [Security Policy](Security.md)
- [Privacy Policy](Documents/Privacy.md)
- [License](License.md)
- [Group Policy Administrative Templates](Documents/PolicyDefinitions)
- [Accessibility Conformance Report for Section 508](Documents/Section508)
- [Versioning](Documents/Versioning.md)

<a name="upstream-readme"></a>

<details>
<summary>Upstream ReadMe</summary>

# ![NanaZip](Assets/NanaZip.png) NanaZip

[![GitHub Actions Build Status](https://github.com/M2Team/NanaZip/actions/workflows/BuildBinaries.yml/badge.svg?branch=master&event=push)](https://github.com/M2Team/NanaZip/actions/workflows/BuildBinaries.yml?query=event%3Apush+branch%3Amaster)
[![Total Downloads](https://img.shields.io/github/downloads/M2Team/NanaZip/total)](https://github.com/M2Team/NanaZip/releases)
[![Rating](https://img.shields.io/endpoint?url=https%3A%2F%2Fmicrosoft-store-badge.fly.dev%2Fapi%2Frating%3FstoreId%3D9N8G7TSCL18R%26market%3DUS&style=flat&color=brightgreen)](https://www.microsoft.com/store/productId/9N8G7TSCL18R)

[![Windows Store - Release Channel](https://img.shields.io/badge/Windows%20Store-Release%20Channel-blue)](https://www.microsoft.com/store/apps/9N8G7TSCL18R)
[![Windows Store - Preview Channel](https://img.shields.io/badge/Windows%20Store-Preview%20Channel-blue)](https://www.microsoft.com/store/apps/9NZL0LRP1BNL)

[![Latest Version - Release Channel](https://img.shields.io/github/v/release/M2Team/NanaZip?display_name=release&sort=date&color=%23a4a61d)](https://github.com/M2Team/NanaZip/releases/latest)
[![Latest Version - Preview Channel](https://img.shields.io/github/v/release/M2Team/NanaZip?include_prereleases&display_name=release&sort=date&color=%23a4a61d)](https://github.com/M2Team/NanaZip/releases)

[![Latest Release Downloads - Release Channel](https://img.shields.io/github/downloads/M2Team/NanaZip/latest/total)](https://github.com/M2Team/NanaZip/releases/latest)
[![Latest Release Downloads - Preview Channel](https://img.shields.io/github/downloads-pre/M2Team/NanaZip/latest/total)](https://github.com/M2Team/NanaZip/releases)

[![Download NanaZip from SourceForge mirror](https://img.shields.io/badge/SourceForge-Download-orange)](https://sourceforge.net/projects/nanazip/files/latest/download)

![ContextMenu](Documents/ContextMenu.png)
![MainWindowLightMode](Documents/MainWindowLightMode.png)
![MainWindowDarkMode](Documents/MainWindowDarkMode.png)

NanaZip is an open source file archiver intended for the modern Windows
experience, forked from the source code of well-known open source file archiver
7-Zip.

**All kinds of contributions will be appreciated. All suggestions, pull
requests, and issues are welcome.**

If you want to sponsor the development of NanaZip, please read the document of
[NanaZip Sponsor Edition](Documents/SponsorEdition.md). It's free for all
NanaZip source code repository contributors.

In general, NanaZip Sponsor Edition is more like contributor's edition, but
we provide a way to buy the honor and make someone look like a source code
contributor, because NanaZip is always a community-friendly open-source project.

If you'd like me to add features or improvements ahead of time, please use
[paid services](https://github.com/MouriNaruto/MouriNaruto/blob/main/PaidServices.md).

Besides NanaZip.org, NanaZip's official project pages are only hosted on GitHub,
Microsoft Store, My Digital Life Forums, SourceForge, and Windows App Community.

Kenji Mouri

## Features

- Inherit features from [7-Zip], [7-Zip ZS] and [7-Zip NSIS].
- Support the dark mode for all GUI components.
- Support the Mica effect on the main window. You will enjoy the full window
  immersive Mica for all GUI components if you are using dark mode with HDR
  disabled.
- Packaging with MSIX for modern deployment experience.
- Support the context menu in Windows 10/11 File Explorer.
- Provide 7-Zip execution alias for helping users to migrate to NanaZip.
- Support the Per-Monitor DPI-Aware for all GUI components.
- Support the i18n for GUI edition of Self Extracting Executable.
- Modernize message boxes and folder browsers.
- Provide the Smart Extraction feature.
- Provide the Open folder after extraction option.
- Provide the policy mechanism for enforcing settings (see
  [Policies.md](/Documents/Policies.md) for details)
- Propagates Mark-of-the-Web to all files by default.
- Provide additional hash algorithms.
  - MD2 (Inherit from 7-Zip ZS, but reimplemented with Windows CNG API)
  - MD4 (Inherit from 7-Zip ZS, but reimplemented with Windows CNG API)
  - MD5 (Inherit from 7-Zip, but reimplemented with Windows CNG API)
  - SHA-1 (Inherit from 7-Zip)
  - SHA-256 (Inherit from 7-Zip)
  - SHA512-224 (Inherit from 7-Zip)
  - SHA512-256 (Inherit from 7-Zip)
  - SHA-384 (Inherit from 7-Zip)
  - SHA-512 (Inherit from 7-Zip)
  - SHA3-224 (Inherit from 7-Zip)
  - SHA3-256 (Inherit from 7-Zip)
  - SHA3-384 (Inherit from 7-Zip)
  - SHA3-512 (Inherit from 7-Zip)
  - SHAKE128 (Inherit from 7-Zip)
  - SHAKE256 (Inherit from 7-Zip)
  - SHAKE128-256 (Inherit from 7-Zip)
  - SHAKE256-512 (Inherit from 7-Zip)
  - ED2K (Implemented with Windows CNG API)
  - AICH (Implemented with Windows CNG API and inlined RHash)
  - BTIH (Implemented with Windows CNG API and inlined RHash)
  - SHA-224 (Implemented with inlined RHash)
  - BLAKE2b (Implemented with RHash)
  - EDON-R 224 (Implemented with RHash)
  - EDON-R 256 (Implemented with RHash)
  - EDON-R 384 (Implemented with RHash)
  - EDON-R 512 (Implemented with RHash)
  - GOST R 34.11-94 (Implemented with RHash)
  - GOST R 34.11-94 CryptoPro (Implemented with RHash)
  - GOST R 34.11-2012 256 (Implemented with RHash)
  - GOST R 34.11-2012 512 (Implemented with RHash)
  - HAS-160 (Implemented with RHash)
  - RIPEMD-160 (Implemented with RHash)
  - Snefru-128 (Implemented with RHash)
  - Snefru-256 (Implemented with RHash)
  - Tiger (Implemented with RHash)
  - Tiger2 (Implemented with RHash)
  - TTH (Implemented with RHash)
  - Whirlpool (Implemented with RHash)
  - XXH32 (Implemented with xxHash)
  - XXH64 (Implemented with xxHash)
  - XXH3_64bits (Implemented with xxHash)
  - XXH3_128bits (Implemented with xxHash)
  - SM3 (Implemented with GmSSL)
- Provide additional codecs. (Note: Decoder can be considered as decompression
  support, Encoder can be considered as compression support, and Archiver can be
  considered as archive format support)
  - Brotli (Decoder & Encoder & Archiver, inherited from 7-Zip ZS)
  - Lizard (Decoder & Encoder & Archiver, inherited from 7-Zip ZS)
  - LZ (Archiver, inherited from 7-Zip ZS)
  - LZ4 (Decoder & Encoder & Archiver, inherited from 7-Zip ZS)
  - LZ5 (Decoder & Encoder & Archiver, inherited from 7-Zip ZS)
  - Zstandard (Decoder & Encoder & Archiver, inherited from 7-Zip ZS)
  - XChaCha20 (Decoder & Encoder, inherited from 7-Zip ZS)
  - XChaCha20-Poly1305 (Decoder & Encoder, inherited from 7-Zip ZS)
  - AES+XChaCha20-Poly1305 (Decoder & Encoder, inherited from 7-Zip ZS)
  - AES+XChaCha20+Ascon (Decoder & Encoder, inherited from 7-Zip ZS)
  - XChaCha20+AES+AEGIS (Decoder & Encoder, inherited from 7-Zip ZS)
  - NSIS (Decoder's NSIS script decompiling support, inherited from 7-Zip NSIS)
  - UFS/UFS2 file system image (Archiver, read-only, both big and little endian)
  - .NET Single File Application bundle (Archiver, read-only, extracting
    compressed files in the bundle are not supported)
  - Electron Archive (asar) (Archiver, read-only)
  - ROMFS file system image (Archiver, read-only)
  - ZealFS v1/v2 file system image (Archiver, read-only)
  - WebAssembly (WASM) binary file (Archiver, read-only)
  - littlefs v1/v2 file system image (Archiver, read-only)
  - exFAT file system image (Archiver, read-only)
  - ZFS file system image (Archiver, read-only)
  - Windows Storage Spaces pool image (Archiver, read-only)
  - Windows Overlay Filter (WOF) compressed data stream (Archiver, read-only)
  - New Executable (NE) file (Archiver, read-only)
  - Linear Executable (LE) file (Archiver, read-only)
  - Package Resource Index (PRI) file (Archiver, read-only)
  - SafeTensors file (Archiver, read-only)
  - GGUF file (Archiver, read-only)
  - Windows Side-by-Side (SxS) compressed file (Archiver, read-only)
  - Windows Registry Hive file (Archiver, read-only)
- Provide additional security mitigations.
  - Enable Control Flow Guard (CFG) to all target binaries for mitigating ROP
    attacks.
  - Mark all x86 and x64 target binaries as compatible with Control-flow
    Enforcement Technology (CET) Shadow Stack.
  - Strict handle checks at runtime to block the use of invalid handles.
  - Disable dynamic code generation in Release builds prevents generating
    malicious code at runtime.
  - Block loading unexpected libraries from remote sources at runtime.
  - Enable Package Integrity Check.
  - Enable EH Continuation Metadata.
  - Enable Signed Returns.
  - Enable disabling child process creation for NanaZip CLI and Self Extracting
    Executables. (Except installer mode of Self Extracting Executables, which
    compiled binaries is not provided in the NanaZip MSIX package.)
- Various UI bug fixes and enhancements.

[7-Zip]: https://7-zip.org/
[7-Zip ZS]: https://github.com/mcmilk/7-Zip-zstd
[7-Zip NSIS]: https://github.com/myfreeer/7z-build-nsis

## Differences between NanaZip and NanaZip Classic

NanaZip plans to have two distribution flavors called NanaZip and NanaZip
Classic. Here are the differences between them.

- NanaZip (Modern)
  - Only MSIX packaged version.
  - Support the context menu in Windows 10/11 File Explorer.
  - Support the file associations.
  - Provide 7-Zip execution alias for helping users to migrate to NanaZip.
  - XAML-based GUI.

- NanaZip Classic (**Work In Progress**)
  - Only portable version which is suitable for Server Core, Windows PE, Windows
    RE, and Wine.
  - Don't have the context menu support.
  - Don't have the file associations support.
  - Don't have the 7-Zip execution alias support.
  - Win32 GUI.

> [!CAUTION]
> NanaZip can be used as portable version if you use the official portable
> release package. It's designed for debugging/testing/development purpose and
> scenarios (a.k.a. Server Core, Windows PE, Windows RE, and Wine) really need
> portable version. But please note that some features is not available, such as
> context menu and file associations. Some issues will not be fixed if you are
> using NanaZip in portable mode.

> [!CAUTION]
> We don't provide any support for users if they are using any non-official
> release packages, such as extracting the files from the MSIX package or copy
> from the NanaZipPackage project output. For example, if you are using the
> files extracted from the MSIX package of NanaZip like Scoop package manager
> does. We hugely recommend you to use the official release packages of NanaZip.
> For example, WinGet package manager uses NanaZip official release package to
> install NanaZip.

## System Requirements

Here are the system requirements starting with NanaZip 6.0:

- Supported Operating Systems:
  - Windows 10, version 2004 (Build 19041) or later
  - Windows Server 2022 (Build 20348) or later
- Supported Platforms:
  - x86 (64-bit)
  - ARM (64-bit)

In general, NanaZip follows the 2025 baseline defined by Kenji Mouri's document,
read [MD23: The baselines of Windows targets for all my open-source projects]
for more information.

[MD23: The baselines of Windows targets for all my open-source projects]: https://github.com/MouriNaruto/MouriDocs/tree/main/docs/23

Note: Due to the Self Extracting Executables (SFX) will be migrated to x86
(64-bit) starting with NanaZip 6.0, it gives users chances to use Self
Extracting Executables (SFX) archives under 64-bit Microsoft official Windows
PE and Windows RE instances:

- For ARM (64-bit) Microsoft official Windows PE and Windows RE, you need to
  make sure you Windows PE and Windows RE images are built with Windows ADK
  Build 25398 or later and integrated the [x64 emulation optional component].
- For ARM (64-bit) Windows 10, I suggest you to upgrade to Windows 11 because
  ARM (64-bit) Windows 11 provides x64 emulation support, and Windows 10 is
  nearly end of support from Microsoft.

[x64 emulation optional component]: https://learn.microsoft.com/en-us/windows-hardware/manufacture/desktop/winpe-add-packages--optional-components-reference?#32

We chose Windows as the major platform for the NanaZip project supported
because Windows has maintained a good and proven ABI and compatibility, and
stands out in the history of computing. But we also care about the non-Windows
platform. Here are the policy for non-Windows platform support:

- The modern flavor of NanaZip won't support non-Windows unless someone ported
  WinRT XAML to POSIX. So, non-Windows support policy is only for NanaZip Core
  and NanaZip Classic.
- The developer team will try best to support Wine which has the Windows Vista
  or later feature level. Currenly tested simply under Wine 9.x.
- We don't support ReactOS and its derivatives because they are too hard to
  support. But testing under the ReactOS and its derivatives may be interesting.

> [!NOTE]
> In theory, NanaZip Classic can run on Windows 10 (Build 10240) or later if
> `ucrtbase.dll` in the `System32` folder has been replaced with version
> 10.0.19041.0 or later. However, this is a high-risk operation and is not
> recommended.

## Download and Installation

Here are some available installation methods for NanaZip.

### Microsoft Store

This is the recommended way to install NanaZip.

Search and install `NanaZip` in Windows Store for the stable release, and `NanaZip
Preview` for the preview release.

Also, you can also click the Microsoft Store link you needed.

- [NanaZip](https://www.microsoft.com/store/apps/9N8G7TSCL18R)
- [NanaZip Preview](https://www.microsoft.com/store/apps/9NZL0LRP1BNL)

### MSIX Package

You can download the MSIX package and the corresponding XML license file from
[GitHub Releases](https://github.com/M2Team/NanaZip/releases). After you have
finished downloading the relevant files, you can use one of the methods
described below to install NanaZip:

> [!NOTE]
> All required dependencies are bundled with NanaZip's MSIX package, as users
> without access to the Microsoft Store may have difficulty obtaining them
> separately. This is intended to make NanaZip more robust and easier to deploy
> in a wide range of environments.

#### App Installer

According to [Install and update the App Installer - MSIX | Microsoft Learn], we
will know that the App Installer ships as part of Windows SKUs which can access
to the Microsoft Store, or you can follow the instructions in the document to
install the App Installer if your Windows SKUs doesn't have access to the
Microsoft Store.

If your environment has the App Installer, you can double click the MSIX package
to install NanaZip.

> [!CAUTION]
> If NanaZip is installed using this method without an Internet connection, you
> must connect to the Internet and launch it once so that Windows can acquire
> the required license. Otherwise, NanaZip may not launch properly.

[Install and update the App Installer - MSIX | Microsoft Learn]: https://learn.microsoft.com/en-us/windows/msix/app-installer/install-update-app-installer

#### Command Line (With license file)

If your downloaded NanaZip release provides the XML license file, you can use
the following command to install NanaZip for all users.

If you open the PowerShell as Administrator, you can execute:

> Add-AppxProvisionedPackage -Online -PackagePath `The path of the MSIX package` -LicensePath `The path of the XML license file`

If you open the Command Prompt as Administrator, you can execute:

> PowerShell -NoLogo -NoProfile -NonInteractive -InputFormat None -ExecutionPolicy Bypass Add-AppxProvisionedPackage -Online -PackagePath `The path of the MSIX package` -LicensePath `The path of the XML license file`

Or you can execute:

> DISM.exe /Online /Add-ProvisionedAppxPackage /PackagePath:`The path of the MSIX package` /LicensePath:`The path of the XML license file`

If you want to uninstall NanaZip if you installed it with this method, you can
use the following command to uninstall NanaZip.

If you open the PowerShell as Administrator, you can execute:

> Get-AppxPackage -Name *40174MouriNaruto.NanaZip* -AllUsers | Remove-AppxPackage -AllUsers -Confirm

#### Command Line (Without license file)

If your downloaded NanaZip release doesn't provide the XML license file, or you
don't want to install NanaZip for all users, you can use the following command
to install NanaZip for the current user.

If you open the PowerShell as Administrator, you can execute:

> Add-AppxPackage -DeferRegistrationWhenPackagesAreInUse -ForceUpdateFromAnyVersion -Path `The path of the MSIX package`

If you open the Command Prompt as Administrator, you can execute:

> PowerShell -NoLogo -NoProfile -NonInteractive -InputFormat None -ExecutionPolicy Bypass Add-AppxPackage -DeferRegistrationWhenPackagesAreInUse -ForceUpdateFromAnyVersion -Path `The path of the MSIX package`

> [!CAUTION]
> If NanaZip is installed using this method without an Internet connection, you
> must connect to the Internet and launch it once so that Windows can acquire
> the required license. Otherwise, NanaZip may not launch properly.

#### Useful Links

- <https://learn.microsoft.com/en-us/powershell/module/appx/add-appxpackage>
- <https://learn.microsoft.com/en-us/powershell/module/dism/add-appxprovisionedpackage>
- <https://learn.microsoft.com/en-us/windows-hardware/manufacture/desktop/dism-app-package--appx-or-appxbundle--servicing-command-line-options>

## Known issues

- If you can't find NanaZip in the context menu, please restart all File
  Explorer processes via Task Manager.
- Due to the design of MSIX, drives' context menu in Explorer only show in
  Windows 11, version 22H2 or later.
- Due to the Microsoft Store limitations, NanaZip 1.2 and later won't support
  languages not mentioned in
  <https://docs.microsoft.com/en-us/windows/uwp/publish/supported-languages>.
- If you turn off the Windows Firewall, NanaZip may fail to install.
  (<https://github.com/M2Team/NanaZip/issues/204>)
  (<https://github.com/microsoft/terminal/issues/12269>)
- Due to the System Settings limitations, starting with Windows 11+
  (Build 22000.1817+ & 22621.1555+), you can launch directly to the Settings
  page for file association for NanaZip.
  (<https://learn.microsoft.com/en-us/windows/uwp/launch-resume/launch-default-apps-settings>)
- Due to the Microsoft Store Licensing API implementation, you will find NanaZip
  will try to access the Internet beginning with NanaZip 3.0 because NanaZip
  needs to use that to check the Sponsor Edition addon licensing status.
- For optimizing the user experience, NanaZip will only check the Sponsor
  Edition addon licensing status at the first time your launch NanaZip File
  Manager. You can click the sponsor button if you want to refresh the status
  after you have purchased or redeemed the Sponsor Edition addon.

## Documents

- [License](License.md)
- [Relevant People](Documents/People.md)
- [Privacy Policy](Documents/Privacy.md)
- [Code of Conduct](CODE_OF_CONDUCT.md)
- [Contributing Guide](CONTRIBUTING.md)
- [NanaZip Sponsor Edition](Documents/SponsorEdition.md)
- [NanaZip Release Notes](Documents/ReleaseNotes.md)
- [NanaZip Preview Release Notes](Documents/ReleaseNotesPreview.md)
- [NanaZip Upstream Synchronization Status](Documents/UpstreamSynchronization.md)
- [NanaZip Group Policy Administrative Templates (ADMX/ADML)](Documents/PolicyDefinitions)
- [NanaZip Accessibility Conformance Report for Section 508](Documents/Section508)
- [Security Policy](Security.md)
- [Versioning](Documents/Versioning.md)
- [My Digital Life Forums](https://forums.mydigitallife.net/threads/84171)

</details>
