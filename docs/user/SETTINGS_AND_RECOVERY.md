# Settings and recovery

A dialog waits for your response in the session that opened it. You can continue working in another session. Use × to close the trace viewer, overview or translation panel and its toolbar control to reopen it.

## File → Settings

OK saves preferences and closes; Apply saves without closing. Cancel abandons
unapplied edits. Restore defaults edits the dialog draft until Apply/OK. Restore
defaults never deletes recovery files. Settings use the existing per-user
Kleiotide QSettings namespace, with validated, versioned values.

Appearance and editing: alignment font family, point size, bold/italic, residue
palette, colored letters/monochrome/backgrounds, identity dots, initial View/Edit
and Overwrite/Insert, editing right-click choice and overview/trace visibility.
The preview shows the chosen font/colors. Ruler sizing follows the alignment
font using the existing readability rules. Use current appearance as defaults
copies the current session's display choices into the dialog draft.
Set separate row and column counts per mouse-wheel step. Horizontal wheel
movement and Ctrl+wheel use the column count.

Residue palette: edit the custom colors for nucleotides and IUPAC symbols.
Select Custom in Appearance and editing to use the palette for new alignments.

Translation: choose a built-in default genetic code, or use the current
session's full custom code. Frames and coding-region coordinates remain
session data and are not global defaults. A new blank document or fresh
FASTA/AB1 import starts with this code without creating an Undo operation.

Files: default FASTA import type initializes new windows. The per-window FASTA import type command remains an explicit choice for imports in that window. Sessions and AB1 retain declared types.

Open, save, export, import, executable-browse and folder dialogs share the last accepted folder across windows and future launches. Suggested filenames are retained. Cancelled navigation leaves this preference unchanged. An unavailable remembered folder falls back to the supplied suggestion or the usual documents/home location. This navigation preference is separate from resettable Settings defaults and is not saved in portable sessions.

BLAST → Recent BLAST searches → Open job from file always starts in the default saved-jobs folder and does not change the ordinary remembered folder. Automatic recovery checkpoints and automatic BLAST job persistence likewise do not change it.

MAFFT: default launcher path and Automatic (safe) or an explicit thread count.
Browse selects a launcher; Test a small alignment actually runs two short
nucleotide rows through that launcher, preserving its report and cancellation.
It does not merely query --version. Per-job Align dialog changes do not update
global defaults. Existing mafft/launcher and mafft/threads values initialize the
new preferences when no new-format preference value exists; old -1 becomes safe
automatic. Unavailable launchers can be replaced in Settings or per job.
On macOS, the launcher search also checks `/opt/homebrew/bin` and
`/usr/local/bin` so Finder-launched sessions can find Homebrew MAFFT.

In **Residue palette**, click a nucleotide or IUPAC swatch to choose its color.
Changing a swatch selects **Custom** under **Appearance and editing**, where
you can preview the palette. Use **Apply** to save the defaults for new
sessions or **Apply to current session** on the appearance tab to update the
open alignment.

## Precedence and existing windows

New clean sessions use the global appearance/code defaults. Opening a .kleio
uses its saved document metadata and view state; missing legacy view fields use
legacy defaults and can use the configured custom palette. View controls still override
the appearance in the current session. Applying global defaults does not change
already open alignment letters, colors, modes, genetic codes or dirty state.

Resource preferences take effect for subsequent work in existing windows in the
same application instance. A busy window defers them until its job finishes.
Other simultaneously running application instances read preferences on restart.
Machine-specific preferences are not added to portable session settings.

## Memory and performance

| Setting | Migration/default value | Meaning |
| --- | --- | --- |
| Additional bulk-edit working limit | 2048 MiB | Existing preflight bound for bulk text/Undo work |
| Undo retention target | 64 MiB | Older history can be pruned; newest command retained even when larger |
| Overview workspace limit | 16 MiB | Bounds overview tile, row index and summary vector storage |
| Overview debounce | 150 ms | Delay before restarting the overview after content changes |

These are separate policies, not a total process RAM cap or an allocation
reservation. Stored alignment/trace evidence, other analyses, allocator overhead
and external MAFFT require additional memory. The overview setting does not
bound every translation/highlight/analysis workspace. Lowering Undo retention
may prune old commands immediately in idle windows. Jobs retain captured limits.

The overview processes bounded column tiles, then retains up to 8192 summaries.
Each column's IUPAC-weighted conservation is calculated before aggregation;
conserved A and conserved C columns do not become falsely variable when binned.
Coverage still includes N/? as non-gap symbols, while they cast no conservation
votes. Protein and mask rows are excluded. Small alignments retain exact column
resolution; long alignments are rendered by grouping complete bounded summaries.
Tooltips report the actual represented column ranges. No full-length evidence
array is allocated, but the scan still visits the stored nucleotide symbols.

## Recovery

Enabled by default, with a 120-second interval, short idle delay and a default
1024 MiB retained-data disk quota. Continuous typing does not indefinitely
postpone a due checkpoint: after twice the interval it can run at the next safe
GUI turn. Busy jobs and open modal editors defer writing. No unconditional crash/OOM handler attempts
to serialize damaged live state.

A checkpoint is a separate .kleio under the application-data recovery folder;
Settings displays the exact location and can open it. It never replaces the
source FASTA, AB1 or saved session. The source is read-stable while a worker
streams the checkpoint; editing in that window is temporarily gated. Writes are reported in the status bar with a Cancel checkpoint button, without opening a progress window. When the safety gate ends, the prior keyboard focus is restored if the window is still active; switching to another window is respected. No second full Document is copied.
The ordinary document saved/dirty state is preserved. Like ordinary .kleio files,
checkpoints restore current data/metadata/evidence; they do not store Undo history.

Up to two completed generations per document are retained within the configured
quota. Replacement is atomic and does not remove the previous completed file
before commit. A temporary replacement may use additional disk space beyond the
retained quota; disk/write/serialization errors and cancellation leave prior
completed generations intact. The status bar reports the result; File → Recovery
status shows the current status. Recovery may refuse oversized sessions, quota
exhaustion or unavailable storage; it is not a guarantee against all data loss.

Each window has a unique locked recovery identity. Active windows/processes are
excluded from recovery choices. Startup without an input file offers available
checkpoints; File → Recover session… is always the manual entry point. A previous
generation can be selected if the newest cannot be read. Native checksums and
strict input validation remain enabled.

- Recover opens a new unsaved window. The claimed old checkpoint is retained
  until the new window saves, commits a new checkpoint, or confirms discard.
- Open copy opens a new unsaved window and leaves the old checkpoint available.
- Discard selected asks for confirmation and deletes only that recovery group's
  generations; original input/output files are untouched.

File → Write recovery checkpoint now (testing only) provides an explicit checkpoint for unsaved
work, including when periodic recovery is disabled. Successful ordinary Save or
confirmed document close/replacement retires that document's recovery files.
FASTA export alone does not retire recovery or falsely mark metadata as saved.
Turning recovery off does not delete previous checkpoints.


## Applying appearance to the current session

**Use current session appearance as defaults** and **Apply to current session** appear together above the main buttons on the appearance page. **Apply to current session** applies the draft appearance and editing choices to this window without saving global defaults or changing its genetic code. Cancel does not undo that explicit action.

## BLAST defaults

The BLAST page separates NCBI HTTPS options from local BLAST+ executables and local search defaults. Executable paths never change HTTPS routing. Each search can override its settings without rewriting global defaults. Local tools are installed separately; the page includes a short download link. See [NCBI BLAST](NCBI_BLAST.md) and [Local BLAST](LOCAL_BLAST.md).


## Manage optional analysis tools

Open **Help → Manage dependencies** and choose **MAFFT** or **BLAST+** to see the detected executable and how it is managed. On Windows, installation and repairs use the same verified versions as Windows setup and require administrator approval. Reinstall and Remove are available for setup-owned copies. The Windows Update button reports whether the bundled version is current.

On Debian, these controls use APT and PolicyKit. Source builds on macOS use an existing Homebrew installation. Kleiotide records packages it installs from this dialog so that it can manage them again. For tools installed separately or pulled in as Debian package recommendations, use the original package manager.
