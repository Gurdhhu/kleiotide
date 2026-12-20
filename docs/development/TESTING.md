# Testing and release checklist

## Automatic suite

Enable BUILD_TESTING and KLEIOTIDE_BUILD_RELEASE_CHECKS, build Release and run the release-check target. The current suite has 54 tests (22 core, ten Qt unit, 22 GUI workflows). It saves release-tests-Release.log and release-tests-Release.xml in the build directory. From Qt Creator, select release-check as the build target and build it; the Run button launches an executable and does not run CTest.

```sh
cmake --build build --config Release --target release-check --parallel 2
ctest --test-dir build -C Release --output-on-failure
```

On Windows the script tools/windows/validate.ps1 can configure/build/test with a specified QtRoot. GUI tests use disposable data and loopback HTTP, never NCBI. Optional installed BLAST+ validation sets KLEIOTIDE_TEST_REAL_BLAST=1 before running kleiotide_local_blast_check. Use isolated test preferences and synthetic/public inputs for external-tool tests.

## 0.31.11 focused acceptance

1. Open a chromatogram in each theme. Check that the square previous and next peak buttons match the height of the imported-call buttons and settings button. Use both arrows before and after toggling the palette.
2. Run Local BLAST with a long query and subject name. Check all 16 headings in Results. Query and hit numbers, query names, and subject names fit their contents. **Graphic summary** has a little extra room beyond the heading. The remaining columns fit their headings. Sort by a numeric column, resize a column by hand, and repeat the search. Check that the headings, sort order and manual width persist. Check the same width behavior in the NCBI results.
3. Build the Windows RC1 installer and run the 54 release checks. On Debian 13, install the package, launch from the desktop and verify **Open With**.

## 0.31.10 focused acceptance

1. Open a chromatogram. Check the square previous and next peak buttons at your usual display scaling. The arrows sit beside the peaks. Switch between SeaView, Kleio and a custom palette in both themes. Check that the peak colors in the navigation buttons and the toolbar chromatogram icon survive theme changes, including when those buttons are disabled. Check that the settings dialog says “Includes calls with two to four peaks.”
2. Close motif search using its × and reopen it from the toolbar. Compare the close button with the trace, overview and translation panels. Check the separator above **Edit → Editing mode**.
3. In Recent BLAST searches, check column widths with a long query name, a long server status and elapsed time. Resize the window and drag a column divider. Retrieve a completed job with a double-click and with Enter. Repeat on a paused job and check that it stays paused. Verify the default widths and sorting in NCBI and local BLAST results.
4. Sort the import groups and representative previews by different columns. Narrow both dialogs until the flexible column reaches its heading width and a scrollbar appears. Copy the representative table and confirm the copied rows follow the visible sort order. Then apply and verify the intended group assignments and selection.
5. Sort a trace-link preview before using both the AB1 dropdown and per-row **Add AB1…**. Verify that each assignment goes to the intended sequence after sorting. In both translation previews, sort by Stops, change the reading frame and verify that the names, amino acids and counts stay on the correct rows.
6. Open similarity sorting and wait for the preview. Switch to a corrected nucleotide model and then to a protein model with protein rows present. Change the minimum overlap and check the new preview. Try Close during calculation and apply a completed order, then Undo.
7. In both quality dialogs, check that the original-Q checkbox appears above the rules button. Sort by a numeric column, change the parameters and verify the refreshed preview and applied edits. Resize the rename preview and drag either divider. Check that both names remain readable and that subsequent window resizing scales the columns proportionally.
8. Give a partition a long name and view the coverage preview in both partition dialogs. Narrow its column until the end of the name is clipped. Check that the beginning remains visible.
9. Build the Windows RC1 installer and run release-check with the MSVC kit. Check for the two previously reported shadowing warnings. On Debian 13, install the package, launch from the desktop and verify **Open With**.

## 0.31.9 focused acceptance

1. Open two sessions with different themes. Check that **Dark mode** is first in View, has its icon and follows the toolbar. Close the trace viewer, alignment overview and translation panel with × and reopen each from its usual control.
2. With Settings, a nested color picker, a file chooser or a merge preview open in one session, edit and save in the other. Check that the owner waits for its dialog. Close dialogs in both orders. Repeat with a modeless search window.
3. Resize the trace panel and change palette, theme and display scaling. Check the two peaks, arrow directions and monochrome gear. With clean preferences expect 60%, 20% and **Exclude hand-edited bases** off. Change all three, try Cancel, then accept. Check navigation in another window and after restart, including an edited call and a reversed trace.
4. In both merge workflows inspect the compact banner, footer and conflict marker. Click the preview and the conflict list in turn. Check A and gaps in both themes. For C and T with a quality-based C suggestion, choose Y, restore C and verify Merge, Undo, FASTA save and clipboard output.
5. Compare the stacked traces with the trace viewer at conflicts involving one, several and no linked reads. Include a reversed trace, a gap between calls, the second partition, a shifted overlap and an internal indel. Scroll the snippets independently. Switch contigs and verify that a result without linked reads hides the trace pane.
6. Only **Find overlap and merge** should show **Result contig**. Try two, five and six source rows. Resize vertically and horizontally. Verify row fit, scrolling past five, readable column headings and independent copies of both tables. Drag the conflict column dividers and check **State counts** takes the remaining width.
7. With disposable jobs, click the Recent BLAST searches headings to sort, including Elapsed. Keep a job selected during a refresh. Cancel a deletion, then confirm and verify the intended file alone disappeared. Check a running job, a separate saved copy, **Open job from file…** and a second session.
8. Build the Windows RC1 installer and run release-check with the MSVC kit. On Debian 13 install the package, launch from the desktop and verify Open With.

## 0.31.8 focused acceptance

1. Link several traces with exact, partial, weak and failed matches. Leave one row unassigned. Compare overlap lengths, identity and the three counts before and after a manual reassignment. Run double-peak calling on two partitions and check the heading of each dialog.
2. Use Previous and Next double peak on both strands and in both spacing modes. Include a triple peak, a four-channel peak, an edited call, a deleted imported call and a partition starting after column 1. Check selection and wraparound. Open the gear, check 60% and 20%, adjust both thresholds and try Cancel. Confirm that navigation leaves the calls intact.
3. Preview aligned reads spanning two partitions. Compare the borders, colored letters and conflict counts. Select a conflict in each direction and choose a source symbol, N, a gap and the original suggestion. Check Apply, Undo, Save FASTA and Copy reads-to-contig alignment as FASTA. Repeat with Find overlap and merge, retaining the placements and switching contigs.
4. Use New alignment from clipboard after a partitioned merge. Paste copied partitioned rows into an empty session, then Undo and Redo. Verify partition names, widths and order. Check that incompatible nonempty destinations still warn.
5. Concatenate inputs with over 250 samples. Sort by sample and by coverage, filter by part of a name in mixed case and clear the filter. Compare the complete copy and export with the retained count. Check that each toolbar padlock acts once and individual gaps can still be changed.
6. Run 16 distinct motif queries, repeat one and inspect the dropdown. Open Hit list below Find. Check name, partition, colored sequence, one-based span, both strands and mismatches with gaps ignored and included. Click a row, close the list and check the selection. Compare clipboard, XLSX, TSV and CSV, including regex hits.
7. Open local nucleotide and protein BLAST and NCBI nucleotide BLAST. Expand Advanced and check scoring and masking. Inspect a hit with multiple HSPs and compare its graphic and tooltip to the query coordinates and identity of each segment. Sort and filter the results.
8. With disposable jobs, stop monitoring after an RID arrives. Reopen Recent BLAST searches in another session, check query, timestamps and status, select two paused jobs and resume. Check that each saved RID is polled without resubmission. Retrieve completed results offline. Cancel Clear BLAST history once, then confirm and verify that automatic jobs are removed and separately saved copies survive.
9. Build the Windows installer and run release-check with the MSVC kit. On Debian 13, install the package, launch from the desktop and check Open With. Check the dialogs in light and dark themes at the usual display scaling.

## 0.31.7 focused acceptance

1. Open a chromatogram and check the coordinate and strand text beneath the plot. Resize the window and the trace panel, scroll the trace, and change the nucleotide palette. The footer should keep its theme text color while the base calls and signal lines follow the nucleotide palette.
2. Repeat in light and dark mode, with forward and reverse-complement traces, and in both Sample spacing and Alignment spacing. Include a trace without original quality scores.
3. Check that the README credits AI assistance for the code and parts of the documentation.

## 0.31.6 focused acceptance

1. Open a dark session with partitions. Open Sequence, a context menu and the palette selector. Compare the disabled labels and subsection rules with the light theme. Check hyperlinks in About, BLAST and Settings and the partition dividers in the overview.
2. With colored letters, select a block containing A, C, G and T in a dark alignment. Compare the selected hues with neighboring residues. Repeat in light mode, then switch to colored backgrounds and check that the usual selection coloring still works.
3. Switch palettes with a trace visible. Check Current and Imported calls, selected calls, an edited call and a reversed trace in both themes and spacing modes. Check that the legend is gone and the source line keeps the filename, base-call count, orientation and partition name when available.
4. Verify the palette order in the toolbar and View menu. Try AliView and SeaView on an alignment that includes gaps and ambiguity codes. Compare colored letters and colored backgrounds in each theme. Save a session using each new palette and reopen it.
5. In Manage partitions, import a RAxML, RAxML-NG or NEXUS file that covers the alignment. Try an unpartitioned and a partitioned alignment, then Apply and Undo. Check labels, column order and trace links. Import a stepped or non-adjacent charset and check that the warning leaves the preview intact. Check overlaps, missing coverage and out-of-range columns.
6. In Concatenate alignments, check the default Include current alignment state in empty, unpartitioned and partitioned windows. Add another file, toggle the checkbox off and back on, and check the resulting partition list and preview.
7. With Kleiotide already running, open a FASTA and a .kleio through the file manager, including from behind a different application. Repeat with Open with and with more than one Kleiotide window open. Check that the newly opened alignment is presented in front.

## 0.31.5 focused acceptance

1. Open a chromatogram in a dark session and select several residues. Include an edited call, a gap and an unselected neighbor. Check that the selected calls are black on the pale band. Repeat on a reversed trace, in both spacing modes and with both selection colors. Clear the selection and confirm the usual text and trace colors.
2. Keep one dark session and one light session open. In each, open Settings and a nested color picker, open a file picker, and try the Edit menu, a context menu and a drop-down. Each should match its owner. Leave a modeless window open while toggling its session theme. Check that other sessions keep their own palettes.
3. In Help → About Kleiotide, click See LICENSE. Verify that a separate, themed window opens with selectable GPL text. Scroll to the bottom, close the viewer, and check that About is still open.
4. In Settings → Residue palette, change an amino acid color and use Apply palette to current session beside the amino acid reset button. Verify the protein and translation displays. Change other settings in the same draft and confirm that the palette action applies only the amino acid colors. Cancel Settings and check that the applied palette is still visible and the saved defaults retain their previous values.
5. On Appearance and editing, verify that both appearance actions sit side by side immediately above the main button row and are available without scrolling. Switch through the other tabs and check that both buttons are hidden. Compare the same layout at your usual Windows display scale.

## 0.31.4 focused acceptance

1. Open a partitioned alignment with traces. Switch light → dark → light twice on Windows at your usual display scale. Compare the Edit/View and Overwrite/Insert switches, Undo/Redo (enabled and disabled), motif search, translation, identity dots, monochrome and the overview plot. Check that controls stay in place and the nucleotide G is gray in dark mode and black in light mode with colored letters.
2. In dark mode with colored backgrounds, compare unselected and selected open and locked gaps. Check that their backgrounds and symbols are legible. Mark a block in one color, then select overlapping and interior subsets in both display modes and themes. Selection should retain its usual fill while individual highlight borders remain visible.
3. In Settings → Appearance and editing, change Dark mode and inspect the font preview. Save the default, open a second session and check that the first session keeps its theme. Use Apply to current session and check that it changes only that session. Save and reopen a session in each theme. Open an older session without a saved theme.
4. In Settings → Residue palette, change two amino acid colors. Check them on an ordinary protein row and on translated codons. Restore the amino acid defaults and verify that the nucleotide swatches are retained. Apply a custom amino acid color to a session, then save and reopen it.
5. Check that Mismatches allowed follows Exclude N-only matches on the second motif row. Switch between options and results in local nucleotide and protein BLAST. On Results, check Search local database, Save table and Close in that order. Check that Save table remains disabled until there is an exportable result. Check the updated Settings text about installing BLAST+ separately.
6. Check that the space before the padlock matches the space between Edit/View and Overwrite/Insert. Toggle Lock/Unlock all gaps from the toolbar and from the Edit menu and confirm both icons. Check the downstream block tooltip.
7. With MAFFT and BLAST+ removed through Kleiotide, configure independently installed versions in Settings. Install the supplied versions through Manage dependencies. Verify that Settings shows the newly managed paths and that manual installations are still present. Cancel or fail an installation and verify that it retains existing paths. Exercise this with MAFFT and all six BLAST+ fields.

## 0.31.3 focused acceptance

1. Select contiguous and separate partitions and move them up and down, including at the first and last positions. Apply and undo the changes. Merge two nucleotide rows with traces from several partitions and verify the full-width consensus, original partition boundaries and untouched source rows.
2. Run literal motif searches at zero, one and several mismatches with IUPAC matching and Ignore gaps both on and off. Check the maximum as the motif changes, and verify that matches stay within a partition. Switch to regular expressions and verify that the mismatch selector is disabled.
3. In concatenation, try the default underscore separator and change the field number while checking the highlighted examples. In trace linking, compare filename and internal sample-name matching, including mixed case, duplicate IDs and multiple matching AB1s. Check that manual assignments survive rule changes.
4. Set one trace to 10% gain and another to 1000%. Switch between traces, save and reopen the session. Resize both panels, wait for a recovery checkpoint and check the heights before and after the write.
5. Highlight adjacent bases and gaps using contrasting colors. Verify the letters in both residue display modes, check the picker’s recent colors, and verify that colors follow cells through editing and save/reopen. Change the column highlight color independently. Cancel the Clear highlighting confirmation, then confirm it. Undo an earlier edit and check that cleared marks stay cleared.
6. Toggle dark mode from the toolbar and from Appearance. Check the alignment, chromatogram, overview and text legibility. In translation, check stop codons in nucleotide and amino-acid display modes. In Edit, lock all gaps, unlock an individual region, and undo. Slide a selection with the downstream block toggle on and off, including at a partition edge, and check the spacing and trace anchors.
7. Confirm Resume job sits above the main buttons on both NCBI BLAST tabs and Save table sits between Search NCBI and Close on Results. Check the external-tool citation links and the Support Kleiotide link in About.
8. Remove setup-owned MAFFT and BLAST+ from Manage dependencies. Restart Kleiotide and verify that the old executable paths are cleared, unrelated custom paths remain intact, and reinstall repopulates empty settings. Repeat the supported paths through APT or Homebrew where available.

## 0.31.2 focused acceptance

1. Move the caret between partitions, including with the arrow keys while scrolling horizontally. Compare the active badge above the ruler with the overview. The compact header should use a single partition-name row.
2. Drag a sequence block adjacent to a partition boundary two or more columns to the right. Check the full shift, new open gaps on unselected rows, and unchanged downstream residues, traces and marks. Repeat with an open gap before the boundary. Repeat on an edited row far below the first row. Undo and Redo must reveal the edited rows and columns.
3. In Concatenate alignments and Manage partitions, use a small fixture with short, all-gap and N-only segments and some single-locus samples. Check blue bar fractions, gray Absent cells, missingness, occupancy counts and disconnected groups. Test minima of 1 and 2. Copy the matrix, save XLSX/TSV/CSV, and verify Apply and Undo restore layout and filtered rows together.
4. Link AB1 to a mixture of ordinary and missing-only nucleotide sequences, both with and without partitions. Missing-only rows should never appear. With linked traces in two partitions, open Delete trace and verify the partition window appears before confirmation. Try Cancel and then remove from only one partition.
5. Check the toolbar ordering and tooltips, the Settings action, and the unchecked Limit to selected sequences box. With the box checked, changing the selected names should restart the search at the first new match.
6. On Windows, open Help → Manage dependencies for a fresh optional-tool install and for a copy registered by a previous Kleiotide installer. Verify UAC cancellation, successful installation, discovery, reinstall and removal. Current and prior setups use the same verified versions, so Update reports that the bundled version is current. Check that external copies remain outside Kleiotide’s ownership. On a disposable Debian 13 or macOS system, test APT or Homebrew install, reinstall, upgrade and removal when applicable. Test refusal to remove an existing system package that Kleiotide did not install.

## 0.31.1 focused acceptance

1. Open Concatenate alignments and drag in FASTA files in separate batches. Check the drop highlight and that the sample table updates each time. Add a partitioned .kleio file, then rename and reorder its individual partitions. Cancel Clear all once, then confirm it with disposable inputs.
2. Try exact names, fields separated by whitespace, underscores or a custom separator, and a mapping table. Verify each mode shows its own controls. Create a duplicate match key and a block with no samples sharing known data. Compare the red error with the amber warning. Expand the sample-count table, enable the minimum partition filter, and compare the filtered counts and percentage of missing cells with a small known example.
3. Scroll across partition boundaries. Check that the leftmost visible name stays above the ruler, subsequent names start at their boundaries, and the overview labels match. Select across a boundary and attempt to drag, lock/unlock gaps, delete, type, and fill with gaps or Ns. The warning should leave the selection, sequence data and history intact. Repeat an ordinary edit inside one partition.
4. In Manage partitions, test moving, double-click renaming, splitting and cancelling a deletion after checking the listed names. Clear selected samples in one partition and verify that only their data and trace links in that block are cleared. Use Delete empty sequences on nucleotide and protein rows, including protein N and a mask. Verify Undo.
5. Link AB1 to two partitions and check that every dialog names its partition. In an unpartitioned session, click a name to preview its trace, then click a residue on another traced or untraced row. Check that the chromatogram follows the residue immediately, including when clicking the previously selected cell again.
6. Start Align selected sequences in a partitioned alignment. The partition picker should open before MAFFT settings. Select a subset of partitions and confirm the result contains only the chosen blocks and selected rows, with the source window unchanged. Repeat the whole-alignment and selected-column workflows, and check that their source and unchecked blocks are preserved.
7. In Export partitions, switch between format and molecule choices. Only RAxML-NG shows a model field for the selected molecule. In the motif bar, use Find repeatedly to advance through cached hits. Edit the motif, the alignment or a search option, then check that Find starts at the first match.
8. [Build the Windows installer](WINDOWS_INSTALLER.md) from the inner source ZIP. Run the release-check target with the MSVC kit. On Debian 13, [install the test package](DEBIAN_PACKAGE.md#install-and-test) and check desktop launching and Open With.

## 0.31.0 focused acceptance

1. Concatenate loci with exact names, a field within names or a mapping table. Check padding, sample coverage, order, partition names and scheme coordinates. Export the paired FASTA and verify that the scheme references the same columns.
2. Edit, split, reorder, merge and clear partitions. Check that groups, residue marks and trace spans follow their cells, including after Undo/Redo and reopening a format-8 session. Open an older .kleio session for compatibility.
3. Preview trace evidence for adjacent loci. Use the partition scope for MAFFT, BLAST, distances and trace tools, and verify that motif searching and translation follow the partition boundaries.
4. Run release-check in the Windows x64 build. The 0.31.0 RC1 tester reported all 54 automatic tests passed. See the [Windows record](WINDOWS_ACCEPTANCE.md) for reported native results.

## 0.30.5 focused acceptance

1. Use the toolbar to save an untitled alignment, undo, and redo. Open five FASTA, AB1, or .kleio files and verify File shows the four most recent. Add another file to the current alignment and verify it does not appear in the list. Check the Kleio adenine color and motif tooltip.
2. Copy and open NCBI BLAST with selected queries that include gaps, case differences, and two identical sequences. Verify the clipboard is ungapped FASTA with original names and duplicates. No query is sent until you submit in the browser. Try minimize, maximize, and restore on each BLAST search window.
3. Use the loopback release tests for a blank RID followed by RTOE and an NCBI failure page. Confirm the status is compact, the missing RID is never polled, and the saved diagnostic shows the current application version.
4. Open Help → Check for updates… and check the no-update and network-error paths. On a machine using a prior build with the updater, use a published newer matching release to exercise confirmation, download, verified ZIP extraction and setup on Windows, or APT installation on Debian 13. Select Cancel before installing to check that the installed version stays in place.
5. Replace an existing Windows RC with the new installer. Confirm the existing version is displayed. Cancel once, then complete the install with Keep settings selected. Repeat with it unchecked under a disposable Windows account, and verify Kleiotide starts with default preferences while sessions and analysis files remain in place. Check silent upgrades preserve settings.

## 0.30.4 focused acceptance

1. On a fresh Windows install, verify that the Kleiotide session, Sanger chromatogram, FASTA and desktop shortcut options are selected. Deselect one association and the shortcut, then upgrade and check that setup remembers both choices.
2. Install MAFFT and BLAST+ with setup. Uninstall and select both tool removal boxes. Verify that MAFFT-7.526 and its empty tmp folder are gone. Reinstall both tools and run an alignment and a local BLAST search.
3. Before installing MAFFT, create an empty `C:\Program Files\Kleiotide Tools\MAFFT-7.526\tmp` to simulate the 0.30.3 leftover. Reinstall and run MAFFT. Repeat with a disposable file inside tmp and check that setup reports the conflict without deleting the file.

Run the MAFFT filesystem regression without registry changes or administrator access by passing the official MAFFT 7.526 Windows ZIP to `tools/windows/check-mafft-lifecycle.ps1`.

## 0.30.3 focused acceptance

1. With empty paths, run MAFFT and local BLAST from their dialogs. Restart and check the matching paths in Settings. Try a different launcher for a single run. Check that the saved path and other defaults survive. Repeat for an empty HTTPS contact email and cancel one submission before confirming.
2. Select the first column, last column, two adjacent columns, then a wide block. Inspect the top pointer or bracket at different zoom levels and Windows display scales. Switch between Kleio, Okabe–Ito and Paul Tol. Check the legend, conservation colors and viewport outline.
3. Upgrade 0.30.2 RC1, then reinstall 0.30.3. Check that Windows Installed apps and the Start menu use the program folder’s Uninstall.exe. Repeat with a fresh custom folder and the side-by-side test installer. Interrupt a tool download and inspect the Retry prompt.
4. On a disposable Windows machine, install both tools through 0.30.3 setup. Verify that all three uninstall cleanup boxes start unchecked. Exercise each independently, including with another Kleiotide installation present. Check that retained tools still run, saved data survive settings cleanup, and reused external tools and copies of unknown origin are ineligible for removal. Repeat a silent upgrade and check that both tools and settings survive.

## 0.30.2 focused acceptance

1. On a clean Windows x64 installation, leave both optional tools selected and choose a desktop shortcut. Start Kleiotide as a standard user. Run MAFFT, create a local database and run local BLAST. Check the six tool paths under Settings. Repeat on Windows 11 ARM with x64 emulation. Test an offline or interrupted download, Retry, skip, an upgrade and uninstall. Check that test and RC shortcuts remain separate.
2. On Debian and an M2 Mac, use Locate beside MAFFT and BLAST+ in Settings and the operation dialogs. Check a Finder launch with Homebrew tools, a manual override, a missing executable, and Settings Cancel.
3. Open a session in folder A and import a read from B. Save As and FASTA, AB1, batch and table exports should start in A. Repeat with FASTA and AB1 inputs, two independent windows, and an untitled alignment. Save As to C and check the next export starts there. Open and BLAST Resume retain their own folder behavior.
4. With a 600-column alignment, move the caret to either end, extend a block and drag the overview. Check that the lower arrow marks the caret column and the upper bracket marks the selection.
5. Change a traced call’s case, replace another base, and insert one. Check that Double peak calling initially excludes them and that clearing the checkbox restores otherwise eligible proposals. Apply an automatic substitution, manually restore its original letter, then verify protection after Undo/Redo, reverse complementation and save/reopen. Check the setting and skipped count in a saved table.
6. On macOS, put the rebuilt app in Applications. Double-click a session when cold and while another session is open, open several sessions at once, and drop a file on the Dock icon. Check Finder’s Open With and Change All, plus AB1 and FASTA as alternate types.

## 0.30.1 focused acceptance

1. Open Double peak calling and confirm the secondary threshold starts at 60%. Hover each setting, label and preview column. The displacement tooltip should explain that one sample is a recorded signal point.
2. Recheck a visibly short secondary peak at a 90% threshold and a site with a broad dominant signal above two smaller peaks. Confirm that the height ratio agrees with the displayed signal and that a site with no clear apex in the tallest signal is skipped.
3. Check a genuine pair that excludes the current symbol. It should start unchecked and show “Detected peak pair does not include the current symbol”. Verify that copy and all three save formats include the updated rules and version.

## 0.30.0 focused acceptance

1. Open an alignment with linked traces. Find Double peak calling in its own section just after Delete trace in the Sequence menu and sequence-name context menu. Switch between Selected and All. Change each threshold and check that the preview refreshes.
2. Use a trace with visually identifiable double peaks, shifted peaks, and sites with three peaks. Inspect the proposed alignment columns by clicking rows. Compare both strands, manually adjusted anchors, and a sequence with gaps. Check the inclusive secondary threshold and the third-peak exclusion. Confirm that positions without an anchor are counted and skipped.
3. Uncheck a supported proposal and review a mismatched or ambiguous current symbol. Copy the preview and save XLSX, TSV and CSV. Check the rules, version, ratios, alignment columns and checked status. Apply changes, then verify Undo/Redo and save/reopen. Verify Cancel leaves residues and trace data intact.

## 0.29.10 focused acceptance

1. Click between calls in the chromatogram and press and release Ctrl or Shift. The insertion caret should stay at the clicked sample. Type a capital nucleotide with Shift. Check both trace spacing modes.
2. Mark a mixture of gaps and residues manually and add low-quality marks on a linked read. Insert and delete gaps or bases before and inside the marked ranges. Drag a block through open gaps and slide it back. Check that surviving marks follow their cells, deleted ones disappear, and new cells start unmarked. Verify Undo/Redo, reverse complement, and save/reopen. Check that column shading still follows its rules.
3. Build the Debian 13 package and run release-check without BLAST+ installed. Install the package and inspect its GPL-3.0-only metadata in GNOME Software. Check the two resize handles in light and dark themes, then run the remaining Debian desktop checks.

## 0.29.9 focused acceptance

1. In File → Settings → Residue palette, click the U and R swatches and choose distinct colors. Check that Custom is selected under Appearance and editing and the preview reflects both changes. Test color-picker Cancel, Settings Cancel, Apply, Restore Defaults and reopened Settings. Check that new alignments use the saved defaults and that Apply to current session updates its alignment and trace legend.
2. Delete an original base between two current calls. Click its crossed-out letter on the Imported line and type a nucleotide. Compare the inserted sample with the deleted call's original sample and check the position relative to surrounding bases. The new call has no original Q.
3. Click blank space between Current calls, a peak without a call, and an open position between peaks. Type a base at each caret. Repeat with both flanks, a reverse-complemented trace, alignment gaps, Sample spacing and Alignment spacing. Verify Undo/Redo, native save/reopen and edited AB1 export.

## 0.29.8 focused acceptance

1. With a linked chromatogram visible, drag across the overview and confirm the trace scrolls during the drag. Drag each panel grip slowly up and down. Each panel should follow the pointer, including after hiding and reopening the other panel.
2. In Edit with Sample spacing, drag an original call towards a neighbor and check it stops before crossing. Verify the alignment text, imported position and Q. Click each flank, check the alignment insertion caret, type a base and verify its signal position. Reposition the inserted base. Repeat with a reversed trace, leading/trailing alignment gaps, and Alignment spacing. Select several bases from the alignment and check the trace displays the selection. Check Undo/Redo, native save/reopen, edited AB1 export in Chromas, and a previous format-5 session.
3. Mark a gap-only selection. Apply a low-quality snapshot to selected traces, unhighlight a qualifying cell, and rerun the same settings. Check the cell is marked again. Save and reopen with both kinds of marks and a column rule. Verify older low-quality rules and exclusions migrate to the shared marks.
4. Hold a click and make a horizontal selection in the top and bottom visible rows. The view should stay on the same rows. Drag outside the viewport to verify continued autoscroll. Change rows and columns per wheel step in Settings and test wheel, horizontal wheel and Ctrl+wheel.
5. Make a custom palette in View and in Settings, including U and an ambiguous base. Check cancel, default settings, session round trip, the trace legend and the inverted selection colors. Verify the Motif search toggle appears beside the alignment overview toggle. Check the Flush alignment label and the Colored residue backgrounds tooltip.
6. Build on Apple Silicon using the README instructions. Open an AB1, edit calls, save/reopen, export and run Homebrew MAFFT after launching from Finder. Repeat the [Windows installer checks](WINDOWS_INSTALLER.md#release-candidate-installation-and-upgrade) and [Debian desktop checks](DEBIAN_PACKAGE.md#install-and-test).

## 0.29.7 focused acceptance

1. Build with MSVC and check the merge preview compiles without the C4456 warning for `label`.
2. In View → Residue display → Colored residue backgrounds, manually highlight an isolated base and an adjacent block. Clear the residue selection and verify the pale fill, dark border and readable letters. Enable a column rule and verify even shading across rows and the ruler in each residue display mode. Repeat with protein rows, translation enabled, two palettes, small and large fonts and Windows scaling.
3. With a chromatogram open, drag across the overview on the 3440×1440 display with the selected block inside, partly outside and fully outside the visible alignment. The alignment follows the drag and the chromatogram recenters on release. The selection remains intact. Repeat by clicking the overview and by scrolling the alignment directly.
4. In View, check the separators around Restore default layout immediately above Alignment font. Hover just above the chromatogram grip and check that only the grip offers resizing. Drag both grips, hide/reopen both panels and restore the default layout.
5. Enable a column rule and low-quality highlighting. Unhighlight one low-quality call and manually mark a different base. Save to `.kleio`, reopen, and verify all three layers and the exclusion. Clear highlighting, save, and reopen to verify the cleared state. Open an earlier session and check that its saved column and quality rules still load.
6. Run the [Windows RC installation and upgrade checks](WINDOWS_INSTALLER.md#release-candidate-installation-and-upgrade), starting with a fresh default-folder install. Follow the [Debian desktop checks](DEBIAN_PACKAGE.md#install-and-test) on Debian 13.

## 0.29.6 focused acceptance

1. Open an alignment with a linked trace. Drag each bottom panel's grip and check that the other panel keeps its height. Hide and reopen each panel in turn. The alignment should gain the freed space, and the reopened panel should return at its prior height. Restore the default layout and verify that the overview is below the chromatogram.
2. Highlight one residue and a block of adjacent residues, then clear the selection to inspect the highlights. Verify that each letter remains legible within its border. Repeat with low-quality highlights, small and large alignment fonts, and Windows display scaling.
3. Run the [Windows RC installation and upgrade checks](WINDOWS_INSTALLER.md#release-candidate-installation-and-upgrade), starting with a fresh install into the default folder before it exists. Follow the [Debian desktop checks](DEBIAN_PACKAGE.md#install-and-test) on a Debian 13 machine.

## 0.29.5 focused acceptance

1. Drag the sides and lower edge of the whole, selected, selected-column and template MAFFT dialogs. Width should change and height should remain fixed. Repeat with nucleotide and protein data at different display scales.
2. Select nonadjacent sequence names and use Prepend row numbers with a custom or empty separator. Check one-based positions in the whole alignment, preview, Cancel, Rename and undo.
3. Open an alignment with traced and untraced rows. Select a traced residue, then an untraced residue, and clear the residue selection. The chromatogram should clear in both cases. Choose a trace in its dropdown and verify it selects its row's first residue.
4. Drag the grips above the chromatogram and overview independently. Verify that the overview stays at the bottom and the other panel keeps its height. Toggle the panels and restore the default layout. Select a single column and a broad range. The top bracket should mark the selection, while the blue viewport frame stays visible.
5. In Highlight → Highlight low-quality calls, test all traces and a selected-name subset. Verify strict threshold, Q0, missing Q, gaps, inserted or edited calls, and reverse traces. Mark a block manually and unhighlight part of it from the right-click menu. Check that sequence data and undo history remain untouched.
6. Run the [Windows RC installation and upgrade checks](WINDOWS_INSTALLER.md#release-candidate-installation-and-upgrade). Follow the [Debian desktop checks](DEBIAN_PACKAGE.md#install-and-test) on a Debian 13 machine.

## 0.29.4 focused acceptance

1. In one window open a file from folder A, save/export in B and open a different file dialog: B should be suggested. Repeat with tables, AB1, executable browsing and directory selection, then restart or launch another instance. Suggested filenames and extension/protection checks must remain correct. Navigate elsewhere and Cancel: the previous folder should remain. Rename/remove a remembered folder and verify a safe fallback. Settings Restore defaults must not erase navigation history.
2. BLAST Resume job must still start in the normal blast-jobs folder. Cancel or load a saved job and confirm the ordinary remembered folder is unchanged. Automatic jobs/recovery must not redirect subsequent dialogs.
3. Select a single residue, a row fragment, a multirow block and ruler columns. Use Select to beginning/end in Edit and the selected-residue context menu. Keep the same rows; extend to alignment column 1 or the last alignment column. Check View/Overwrite/Insert, ragged rows, horizontal scrolling, Clear fragment selection and independent name selection. These commands must not change sequence letters, dirty state or history.
4. Verify the new selection section is just above Rename, and the three existing motif commands have their own section. Existing shortcuts and right-click gap-edit modes retain their behavior.
5. Start with a distant vertical scroll and use each Sequence → Select family: type/traces, all/invert, groups, one per group, names/regular expressions, duplicates, motif and random. The uppermost selected row must become visible; horizontal position and residue selection stay unchanged. No-match/cancel/unselect must not jump. Reopen a session and verify its saved scroll position still wins.
6. Inspect Download MAFFT in whole/selected/column options, full/fragment template workflows and Settings. It opens the official platform-appropriate page without changing options or starting a download. Check compact layout at 100/125/150/200% scaling.

## General native and distribution checks

- Open FASTA/AB1/native sessions, edit, Undo/Redo, copy across windows, save/reopen and inspect original trace evidence. New session format 6 requires 0.29.8 or later. Formats 1–5 remain readable.
- Verify Explorer Open With, drag/drop and multiple interactive windows. Retest native DPI, name-divider cursor and compact dialogs.
- Test real MAFFT success/cancellation and local BLAST tools. For NCBI use one authorized small public query; retain RID/diagnostics and resume it instead of submitting repeated copies.
- Test protected/unwritable paths, final suffix/overwrite checks, failed/cancelled writes and source-file protection. Do not use the only copy of valuable data for crash/full-disk tests.
- Build the matching installer and test launch, TLS, file opening, uninstall/reinstall on a clean machine without Qt/development tools. Keep matching source and third-party notices with binaries.
- Record the exact application/installer revision, Windows/Qt/compiler, external-tool versions and per-check Pass/Fail/Not tested. A previous version's success is not acceptance of changed code.

See [Windows acceptance](WINDOWS_ACCEPTANCE.md), [installer preparation](WINDOWS_INSTALLER.md) and [ARM status](ARM64_COMPATIBILITY.md). No automated offscreen GUI result alone establishes native display/TLS or external-reader behavior.
