# Residue colors

Choose View → Residue palette or the toolbar swatch dropdown. Kleio preserves
the previously accepted colors. Alternative palettes keep letters as redundant
base identifiers; colors alone are not required to distinguish residues.

Choose **Custom…** in View → Residue palette to set the current alignment's
colors, or open **Settings → Residue palette** to set defaults for new
alignments. A, C, G, T, U and each IUPAC ambiguity symbol can be set separately.

| Palette | A | C | G | T / U |
| --- | --- | --- | --- | --- |
| Kleio | #B47D00 | #0000FF | #000000 | #FF0000 |
| Chromas | #008040 | #0000FF | #000000 | #FF0000 |
| AliView | #87D66C | #6767F2 | #5A5A5A | #E28F84 |
| SeaView | #E34E1B | #83F54F | #FEFE54 | #181AF5 |
| Kleio high contrast | #8B6500 | #0050A4 | #202020 | #A00070 |
| Okabe–Ito | #E69F00 | #0072B2 | #009E73 | #CC79A7 |
| Paul Tol bright | #CCBB44 | #4477AA | #228833 | #AA3377 |

These are the base colors used for cell backgrounds and swatches. High contrast
is a custom set. The other two alternatives select four colors from the original
[Okabe–Ito Color Universal Design palette](https://jfly.uni-koeln.de/color/) and
[Paul Tol bright scheme](https://sronpersonalpages.nl/~pault/). Assignment of these
colors to nucleotides is specific to Kleiotide.

For AliView, SeaView, Kleio high contrast, Okabe–Ito and Paul Tol colored letters and trace channels, a base color is darkened in
5% RGB steps until its nominal contrast against white is at least 4.5:1. Thus the
letter/channel ink can be darker than the corresponding base background above.
Background mode chooses whichever of pure black or white has the larger contrast
ratio. Calculations use sRGB relative luminance and the
[W3C contrast formula](https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum.html).
Tests cover the nominal colors; this is not a claim of whole-application WCAG
conformance or identical perception for every form of color-vision deficiency.

Kleio and Chromas keep their light-mode base inks exact, including red #FF0000;
their letter colors are not subject to the 4.5:1 adaptation.

Kleio colored letters retain the existing ambiguity purple and light gap
colors. Other palettes give ambiguities, N and ? neutral gray styling;
gaps use neutral gray backgrounds in background mode. Monochrome uses near-black
letters and darker gray gaps. Masks remain dark gray with no residue cell fill.
In Colored residue backgrounds, selection uses opposite colors for both the
cell and its symbol. For example, black becomes white, green becomes red,
and blue becomes yellow. Colored letters and Monochrome use blue/yellow
selection cues. Identity dots keep each actual residue's colors.

Display choices alter rendering only. The selected palette also colors the four
trace channels and their legend. Monochrome and colored backgrounds apply to the
alignment grid; trace evidence labels retain their editing/provenance cues.
Overview conservation uses its independent blue/orange scale. New sessions save
both preferences as optional view metadata; FASTA contains only real symbols.

## Protein colors

Protein colors use fixed Clustal-style chemical families, independent
of conservation or gaps, with a distinct shade for every standard amino acid.
Hydrophobic blue: A #99B5F5, I #7896DB, L #6285D0, M #8AA1E8, F #456BB7,
W #3658A0, V #A8C4F5. Basic red: K #F01505, R #D32232, O #B83A22.
Acidic magenta: D #AB37AB, E #CA66CA. Polar green: N #129B22, Q #4CAD37,
S #6EC859, T #2BBE72. C/U pink: C #EE9494, U #D77878.
G #F09048, P #C0C000. H/Y cyan: H #139493, Y #55BDBB.
Ambiguous B #8D7D8D, Z #9C869C, J #777F92, X #777777, ? #929292.
Stops #C62828. Gaps are uncolored. Symbol foregrounds are selected for contrast;
letter colors on white are darkened as needed. Shade choices are application
presentation choices, not additional biological categories.


## Theme and cell highlights

Use **View → Dark mode** or the matching toolbar icon to change this session’s theme. In Settings → Appearance and editing, the checkbox previews and sets the default for new sessions. Use **Apply to current session** to apply it to the open session. A saved session remembers its theme. Dialogs, pickers, and menus follow the originating session. Use **Highlight selected bases…** to choose a color for the current selection, including gaps. The picker remembers recent colors, and a native session preserves each mark and its color. Highlighted letters use the usual residue colors in both viewing modes. **Column highlight color…** controls automatic column shading. **Clear highlighting** removes both automatic and manual highlights after confirmation.


Selections use their usual fill even over manually marked cells. The marks remain visible as colored borders. In dark mode with colored backgrounds, unselected gap cells are dark gray with white symbols and selected gap cells are light gray with black symbols.

In Settings → Residue palette, the **Amino acid palette** section changes colors for protein rows and translated codons. Its reset button restores the amino acid colors independently of the nucleotide palette. Use **Apply palette to current session** to update just the open session’s amino acid colors. A saved session retains its amino acid colors.


The chromatogram uses colored nucleotide letters in both the Current and Imported rows. Selected letters keep their palette hues. In dark mode the selected letter shades adapt to the pale selection band.
