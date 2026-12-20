# Windows acceptance record

This record summarizes reported native testing; it is distinct from automated fixture results. Tests not expressly reported remain unestablished.

## 0.31.11 RC 1 testing

Native Windows acceptance is pending. See the [focused checklist](TESTING.md#03111-focused-acceptance).

## 0.31.10 RC 2 testing

The Windows x64 laptop passed all 54 release tests and built the RC2 installer.
The tester confirmed the requested changes in the focused checklist except
Local BLAST results, which lost their headings and column widths during a
search. The tester also found that the peak navigation buttons were taller
than their neighbors. Debian installation and desktop integration were outside
this run.

## 0.31.10 RC 1 testing

Windows x64 with Qt 6.5.3 and MSVC 2022 compiled and linked the application and
test executables. The release target passed 53 of 54 tests. The merge check
failed at the placement table height assertion, so the installer step did not run.

## 0.31.9 RC 1 testing

All 54 release tests and the Windows portions of the eight focused checks passed
on the Windows x64 laptop. The tester confirmed independent session dialogs,
panel controls, peak settings, merge layouts and traces, BLAST job management
and the Windows installer build. MSVC reported C4456 in the alignment view and
C4458 in the BLAST dialog. Debian installation and desktop integration were
outside this run.

## 0.31.8 RC 1 testing

The Windows x64 laptop passed all 54 release tests and the Windows portions of all nine focused checks. The tester verified trace mapping and navigation, both merge workflows, partitioned clipboard transfers, the full concatenation preview, gap actions, motif reports, BLAST graphics, job management and the installer build. Follow-up requests covered conflict readability, trace evidence and dialog layout. Debian installation and desktop integration were outside this run.

## 0.31.7 RC 1 testing

The Windows x64 laptop passed all 54 release tests and all three focused checks. The coordinate and strand labels kept their theme color through resizing, scrolling and palette changes on both strands, in both spacing modes and themes, including a trace without original quality scores. The README credit was verified.

## 0.31.6 RC 1 testing

The Windows x64 laptop passed all 54 release tests and all seven focused checks covering dark-mode contrast, alignment and chromatogram call colors, the new nucleotide palettes, partition import, concatenation using the current alignment, and foreground activation from Explorer. Follow-up testing found that the chromatogram footer could change color during resizing.

## 0.31.5 RC 1 testing

The Windows x64 laptop passed all 54 release tests and all five focused checks covering trace selection contrast, per-session dialog and menu palettes, the license viewer, the amino acid palette action, and the Appearance and editing footer.

## 0.31.4 RC 1 testing

The Windows x64 laptop passed all 54 release tests and all seven focused checks, including stable theme switching, selection highlighting, dark mode scope, amino acid colors, motif and local BLAST controls, gap-lock icons, and managed MAFFT and BLAST+ paths. Follow-up testing found low contrast for selected trace calls in dark mode and requested matching palettes for dialogs and menus.

## 0.31.3 RC 1 testing

The Windows laptop passed all 54 release tests and the focused checks for partitions, motif mismatches, identifier matching, trace gain, colored highlights, gap locking, the NCBI BLAST footer and dependency removal. Dark mode failed focused acceptance because switching themes changed toolbar geometry and left stale or low-contrast colors. Dependency management was tested on Windows only. MSVC reported C4456 for the ruler’s local variable in alignment_view.cpp.

## 0.31.2 RC 1 testing

The Windows laptop passed all 54 automatic tests. The tester confirmed the partition header, boundary dragging and Undo/Redo, coverage reports, trace assignment and deletion scope, and the toolbar and motif controls. Dependency management was exercised on Windows only.

## 0.31.1 RC 1 testing

The Windows x64 laptop passed all 54 automatic tests and the seven focused workflow checks. The tester built and installed the RC1 installer and confirmed a live in-app update from v0.30.5. Native Debian acceptance was still pending.

## 0.31.0 RC 1 testing

The tester reported all 54 automatic tests passed on the Windows laptop. The feedback covered concatenation, partition labels and scope, edits at partition boundaries, MAFFT results, motif search and chromatogram navigation.

## 0.30.5 to 0.30.1 RC 1 testing

| Version | Windows automatic tests | Reported native results |
|---|---:|---|
| 0.30.5 | 52/52 | Toolbar, recent files, BLAST browser handoff and window controls, no-update and network-error handling, and Windows replacement/settings choices passed. Live upgrades were still pending. |
| 0.30.4 | 52/52 | Fresh-install defaults, upgrade choices and MAFFT reinstall after cleanup passed. A leftover directory containing a file was preserved and reported as a conflict. |
| 0.30.3 | 52/52 | First-run settings, overview indicators, installer upgrade and associations passed. MAFFT reinstall failed after uninstall left an empty temporary directory. |
| 0.30.2 | 52/52 | Optional tool installation on Windows x64, save/export paths, overview indicators and protection of hand-edited calls passed. |
| 0.30.1 | 51/51 | The revised double-peak ratios, defaults, tooltips and review text passed. |

## 0.30.0 RC 1 testing

The Windows x64 laptop passed all 51 automatic tests. The tester confirmed
the double peak menus, preview, scope changes, copy and export, and the undo
and session workflows. The report noted peak-height ratios that appeared too
high and proposals drawn from two smaller peaks in a noisy chromatogram.

## 0.29.10 RC 1 testing

The Windows x64 laptop passed all 49 automatic tests. The tester confirmed
that modifier keys keep the insertion caret in place and that marks follow
cells through edits, undo, reversal and session save/reload. Native Debian
license display and resize-handle checks are pending.

## 0.29.9 RC 1 testing

The Windows x64 laptop passed 49/49 automatic tests. The tester confirmed
the Settings palette controls and native and AB1 round trips for deleted-call
and open-sample insertion. The report identified modifier keys cancelling
the insertion caret and highlights staying behind when cells moved.

On Debian 13 GNOME, the tester reported successful package installation, file
associations, HTTPS and local BLAST, and local MAFFT. The 0.29.9 release target
stopped at two automatic test failures. The report also identified missing
license metadata and low-contrast resize handles.

## 0.29.7 RC 2 testing

All 49 automatic tests passed on the Windows x64 testing laptop. The tester
confirmed the merge warning was resolved and highlighting rendered as intended.
The tester requested a return to simultaneous overview and chromatogram scrolling,
and reported jumps during panel resizing. Layout and highlight persistence
checks were partially accepted. Windows fresh-install/upgrade and Debian desktop
checks are pending.

## 0.29.6 RC 1 testing

All 49 automatic tests passed on the Windows x64 laptop. The tester confirmed
that the two bottom panels resize, hide, and reopen independently and that
Restore default layout places the overview below the chromatogram. Manual
highlight borders left the letters clear, but were hard to see on colored
cells. The report also identified striped column highlights, overview drag
lag when the selection extended offscreen, a dead resize cursor above the
trace grip and a shadowed-variable MSVC warning in the merge preview.
Windows fresh-install/upgrade and Debian desktop checks are pending.

## 0.29.5 RC 1 testing

The Windows x64 laptop passed all 49 automatic tests. The tester confirmed
MAFFT dialog resizing, prepending row numbers, trace selection and clearing,
and the low-quality and manual highlight commands. Hiding a bottom panel
changed the other panel's height. The default install folder was rejected
until the tester created it, and per-residue highlight borders obscured
letters. The full Windows upgrade and Debian desktop checks are pending.

## Latest accepted baseline: 0.29.4 test 1

All 48 automatic and six focused manual checks passed on the Windows x64
testing laptop. A colleague also reported successful installation, MAFFT safe
thread selection and the main workflows on a Windows 11 ARM Snapdragon laptop
under x64 emulation.

## Previous baseline: 0.29.3 test 1

Reported on 2 November 2026: all **47 automatic tests passed** on the native Windows laptop. All seven focused manual checks passed: draggable distance names/columns and result-only copies, identical detailed table content across formats, separate composition setting/value cells, numeric append renaming and separators/history, recovery keyboard focus in both editing modes and across windows, BLAST+ links and compact layout, and documentation/link/installation paths.

## Previous baseline: 0.29.2 test 1

Reported on 1 November 2026: all **47 automatic tests passed** on the tester's Windows laptop. Focused manual checks passed for menus, distance UI, table format/suffix choices, BLAST settings/results and links, group exchange, nucleotide/protein statistics, editable sessions during BLAST, status indicators, compact dialogs and DPI, preview column resizing/copying, unchanged trace assignments, trace activation, improved terminal signal mapping/AB1 export and SPART lowercase sanitation.

The report identified follow-up defects addressed in 0.29.3: distance names were still in a fixed-width row header; method descriptions differed across table formats; composition settings were packed into single cells; numeric batch naming replaced titles; recovery could leave keyboard input unfocused. The tester also requested BLAST+ download links and public documentation cleanup. The subsequent 0.29.3 report accepted those fixes.

## Earlier baseline history

| Version | Reported automatic result | Scope |
| --- | --- | --- |
| 0.26.11 | 30/30 | Editing, groups, traces, analyses, real MAFFT and x64 display checks |
| 0.26.12 | 33/33 | Mode/toolbar controls, exports and MAFFT Automatic on x64 |
| 0.27.0 | 37/37 | Settings, recovery and resource behavior |
| 0.27.1 / 0.27.2 | 38/38 | Overview updates, file opening, recovery and session additions |
| 0.28.0 / 0.28.1 | 41/41 | Trace linking and nucleotide HTTPS BLAST; remote protein/external searches remained pending |
| 0.29.0 | 41/41 | Local databases/searches, SPART/tables, merge/quality UI; remote protein removed |
| 0.29.1 test 2 | 41/41 | Suffixes, GenBank metadata/links, automatic previews, sanitation and compact dialogs |
| 0.29.2 test 1 | 47/47 | Full focused report summarized above |
| 0.29.3 test 1 | 47/47 | All seven focused checks passed |

These are user-reported passes, not a claim that every historic package was independently reproduced by the current maintainer environment. Earlier detailed reports remain in Git history.

## Platforms and outstanding acceptance

The principal testing laptop runs Windows 11 x64 with an AMD Ryzen 7 6800H and 32 GB RAM. The established build workflow uses Qt 6.5.3/MSVC2022 x64 Release; record the actual kit for each subsequent build. This hardware is a tested configuration, not a minimum requirement.

On an ARM64 Windows 11 Snapdragon laptop, x64-emulated installation/basic editing was reported for 0.26.11 test 2. MAFFT 7.526 with explicit Threads=1 worked; Automatic/core-detection previously failed. Current ARM MAFFT Automatic/fallback, broader ARM workflows and changed-version acceptance remain outstanding. See [ARM64_COMPATIBILITY.md](ARM64_COMPATIBILITY.md).

Record any new clean-machine HTTPS/TLS and install/uninstall results with the tested RC.
