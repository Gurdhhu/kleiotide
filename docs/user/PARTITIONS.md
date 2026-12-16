# Concatenating and editing partitions

Open **Partitions → Concatenate alignments…** and add alignments using **Browse** or by dropping files onto the input list. **Include current alignment** starts checked in a nonempty window and adds a snapshot of its alignment, including any existing partitions. Drag partitions to reorder them. Double-click an input name to edit the partition label. Select nucleotide or protein input. Native Kleiotide sessions preserve typed rows and linked traces. Each partition in an input session appears as a separate row that you can rename or reorder. The preview reports exclusions and shows where short segments will be padded with gaps.

| Match samples by | How to use it |
|---|---|
| Exact sequence names | Use identical, case-sensitive full headers for the same sample in each file. |
| Identifier within sequence name | Under **Field separator**, choose underscore (the default), whitespace, or a literal custom separator. Count fields from 1 and check the highlighted identifiers in the examples. For example, use underscore and field 2 to match `ITS_V123_read1` with `LSU_V123_read2` and name the output sample `V123`. Repeated whitespace counts as one delimiter. Other delimiters preserve empty fields. |
| Mapping table | Load a TSV, CSV, or XLSX file. Assign the output sample-name column and a source-name column for every input. A blank source cell gives a gap-only segment. Each nonblank cell must resolve to one eligible input row. |

Duplicate keys within an input and missing identifier fields stop the preview. For exact and identifier matching, a sample found in only some files receives gaps in the other partitions. The coverage matrix shows **Data** with a blue bar proportional to known cells in the partition. **Absent** includes unmatched samples and segments with only gaps or unknown symbols. Hover for the count or reason. Expand **Samples by number of partitions with data** to see the number of retained samples at each coverage level. You can exclude samples with known data in fewer than a chosen number of partitions. A minimum of 1 excludes only samples with no known data. The missingness percentage counts all gaps, unknown symbols and absent or padded cells in the retained alignment. An amber warning names any partition with no retained samples sharing known data with another partition.

The preview lists every retained sample. Click a heading to sort by name or by the fraction of known sites in that partition. Type part of a sample name to filter the display regardless of case. Copy, export and concatenation use the full retained set.

**Open concatenated alignment** creates a new window. **Save partition scheme…** in the concatenation dialog saves the preview coordinates. The alignment and overview name each partition. The ruler pins the leftmost visible partition as you scroll. The active partition is highlighted above the ruler and in the overview. Hover over a residue to see its partition and local column.

**Partition diagnostics** reports the number of samples with data and the percentage of missing cells per partition. Partitions in different numbered groups are disconnected because no chain of shared samples with known data links the groups. The summary shows how many samples have data in every partition. **Copy table** copies the full sample matrix. **Save table** saves it alongside the occupancy counts and diagnostics in XLSX, TSV or CSV.

## Editing and exporting

Copy selected sequence names as FASTA and use **Paste sequences** in an empty session to bring over the partition layout. Undo removes the rows and their new layout together. In a populated session, partition names, widths and order must agree.

Use **Import partition file…** in **Manage partitions** to preview a RAxML, RAxML-NG or NEXUS CHARSET scheme. A scheme must cover every alignment column once, with one continuous block per partition. Kleiotide reports stepped, non-adjacent, overlapping, missing or out-of-range columns before replacing the preview. Click **Apply** to commit the new scheme. Column and residue order are preserved, and a trace that crosses a new boundary is split into linked spans. If a new block spans old partitions with different genetic codes, its code comes from the partition at the start of the block.

Under **Manage partitions…**, split, rename, move, merge adjacent partitions, delete partitions with their columns, or remove the labels while retaining the columns. Double-click a partition to rename it. Select several partitions to move them together. The same coverage preview and diagnostics are available here. Applying a coverage filter removes those samples from the alignment while keeping mask rows. Apply commits the layout and sample changes as one undoable edit. Each partition pads its rows independently. An insertion can grow its current partition and shift the downstream display coordinates. The downstream sequences and evidence travel with their partitions. Select cells within one partition when dragging or editing a fragment. Dragging past its right edge adds open gaps to make room and moves later partitions together. Undo and Redo reveal the edited site.

Sequence transformations use the partition containing the selected column or the caret. Analysis and trace actions offer a partition scope. MAFFT asks which partitions to use before its main settings. **Align selected sequences** opens a result containing only the selected rows and chosen partitions. BLAST submits separate queries for each sample and partition. Distances use the chosen sites and their existing missing-data rules. Motifs and translation stay within partition boundaries.

Use **Clear selected samples in one partition…** to replace their data with gaps and remove their trace links from that block. The sample rows and their other partitions stay in the alignment. **Alignment → Delete empty sequences** removes full rows containing only gaps and unknown symbols (N or ? for nucleotide rows, X or ? for protein rows). Deleting selected sequence names removes their rows from the full alignment. When adding or pasting data, choose a partition. If incoming names match empty segments, the dialog can fill those segments explicitly.

Use **Save** to preserve the editable partition and trace state in a `.kleio` session. **Export partitions…** offers RAxML-style text, RAxML-NG, and NEXUS charsets. RAxML-NG shows a model field for the chosen molecule type. You can save a FASTA of the same layout and chosen molecule type alongside the scheme. Ordinary FASTA export joins the partitions and writes both kinds of editor gaps as `-`.

## Reviewing chromatograms

When batch linking AB1 files, check the partition name at the top of each linking dialog. Gap-only and unknown-only rows are left out. When deleting traces, choose the partitions before confirming.

Click one sequence name to preview its chromatogram at the current alignment column. The alignment caret stays in place. If the chosen sample has no trace in that partition, the pane displays an empty view and a message. Click or move the caret in the alignment to resume following it.
