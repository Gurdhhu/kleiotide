# NCBI nucleotide BLAST (HTTPS)

Use BLAST → NCBI nucleotide BLAST. NCBI protein searches and all BLAST+ remote
search options were removed in 0.29.0. See [Local BLAST](LOCAL_BLAST.md) for local searches.
Choose selected nucleotide names or all nucleotide rows. Gaps are removed,
case is normalized and ? becomes N. Identical queries share a search and expand
back to their original names and submission ordinals in the table. Only synthetic
query IDs and sequence text are sent; names and traces stay on this computer.

For a browser search, choose **Open NCBI BLAST and copy query**, then paste into the nucleotide BLAST form. The clipboard contains the selected scope as ungapped FASTA with the original names and duplicate sequences. Choose the search settings on the website and submit there.

Settings → BLAST separates HTTPS defaults from the optional local executables.
Expand **Advanced** to adjust scoring and masking. HTTPS offers core_nt and the listed databases, megablast/blastn, target count,
E value, identity/query-cover result filters, documented scoring/masking options
and a monitoring limit. A valid contact email (marked *) is required. Review the
submission summary before sending. Your first confirmed submission fills an empty contact email in Settings. Later per-search overrides apply only to that search.

Contacts are spaced by at least ten seconds and the same RID is polled at most
once per minute. The countdown is the next allowed contact, not a completion
prediction. Search windows are modeless and use a snapshot of names and sequences taken when opened; you can edit the originating alignment without changing pending queries.
Large batches respect the existing off-peak policy. Query limits remain 100,000
residues per query, 20 million residues/20,000 unique queries per public job,
64 MiB accumulated raw results and 500,000 expanded table rows.

Open **Recent BLAST searches** to review automatically saved jobs across sessions. Click any heading to sort. Select a job to inspect the query, local start time, elapsed time, last server reply and next scheduled check. **Stop monitoring** pauses local checks and cancels the remaining resume queue. NCBI can still finish the request. Select one or more unfinished searches and choose **Resume job…**. Kleiotide processes them in order and asks before each job. A job without an RID may require a new submission.

**Retrieve results** opens a completed job and its cached metadata offline. **Open job from file…** opens a separate JSON copy or an older saved job. **Delete selected job** asks you to confirm removal of the selected local jobs. Stop monitoring a running job before deleting it. Separately saved copies survive both deletion actions. **Clear BLAST history** asks before deleting automatic job files, including locally stored names, sequences, results and request IDs. Finish or stop monitoring first. Keep a separate job copy for anything you want to retain.

Stopping monitoring or reaching the time limit retains completed results and any saved RID.
Resume reuses that RID; it never silently submits another copy. Retired external
remote/protein jobs cannot restart through this interface. Standard older
nucleotide HTTPS jobs remain compatible; older jobs lacking alias ordinals
cannot recover interleaved original numbering that was never saved.

**Graphic summary** places each high-scoring segment pair (HSP) on a line spanning the full query. Hover to read its position and identity. Orange indicates below 70%, purple 70% to below 90%, blue 90% to below 98% and teal 98% or higher. Exports retain the 21 data columns. Query numbers follow original submitted order, including
duplicate aliases. Hit numbers restart within each query, ranked by decreasing
identity. Query cover is the union of all HSP query spans; identity, E value,
alignment length, mismatches, coordinates and bit score describe the best
bit-score HSP. GenBank fields can be absent. Fetch GenBank metadata retries
missing supplementary record data without redoing BLAST.

Save table offers XLSX, TSV and CSV, with the same settings and results. XLSX separates them into worksheets; plain tables put settings first. CSV/TSV protect formula-like text. XLSX uses literal text, numeric metrics and real
accession hyperlink relationships. Open RID at NCBI opens the same request with
explicit program context. Save diagnostic report omits query sequences; saved
job copies contain sequence text/names. Review paths, RIDs and server messages
before sharing either file.


GenBank sequence release dates use GBSeq_create-date; Authors uses direct-submission authors. Missing record fields remain blank. A visible status inset distinguishes Ready, Search in progress, Fetching GenBank metadata, Completed, Failed and Cancelled monitoring. WAITING is a server status, not a transport error or an estimated completion time. A small query can still wait on NCBI; no client timeout establishes that the remote server stopped its job.
