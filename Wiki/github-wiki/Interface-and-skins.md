# Interface and skins

The Configuration Editor shows the same configuration in three presentations (Modern cards, Modern rows, Legacy editor), and the modern ones come in five skins. This page names the parts of the screen, says what each skin is meant to do and what it looks like, and says why there is a modern editor when the original one is still there.

No presentation and no skin changes the sound. Only the screen differs, and the configuration file that is saved is the same.

## One line of the configuration is one box on the screen

The configuration file (`config.txt`) is text: lines such as `Preamp: -6 dB` and `Filter: ON PK Fc 1000 Hz Gain 6 dB Q 0.71`, one below the other. The engine processes them from top to bottom.

The editor shows each line as one box. The order of the boxes is the order of processing. A box drawn in two layers is a **card**; a box drawn in one layer is a **row**.

## Cards and rows

<img src="skinshot_en_studio_dark_filter_normal.png" width="760"><br><em>A card: a header strip on top, the controls below it</em>

<img src="skinshot_en_studio_dark_rows-filter_normal.png" width="760"><br><em>A row: the same parts at the left, the controls beside them</em>

Both pictures show the same line (a peaking filter at 1000 Hz, +6 dB). The parts and what they do are identical; only the layout differs.

* A **card** has the line's name and summary in its header, so a folded line is easy to recognize. Each line takes more height.
* A **row** is lower by the header strip. The filter above is 135 pixels high as a card and 84 as a row. For a configuration with dozens of filters on one screen, rows are the better fit.

A new installation starts in Modern rows with the Studio Glass skin. After an update from an earlier version, the presentation you used stays.

### The parts of a box

A card's header strip (in a row, the left side) holds these parts, from the left:

| Part | What it does |
| --- | --- |
| Fold button (`v`) | Folds or unfolds the controls. A folded line is still applied. Rows do not have it. |
| Number | The line's position in the configuration. |
| Power | Turns the line off or on. A line that is off stays in the configuration file but is not applied. |
| `+` | Adds a new line. |
| Bin | Removes this line. |
| `</>` (Edit as text) | Edits the line as the text the configuration file holds. Use it for a value the controls do not offer. |
| Type mark and name | Which command the line is (peaking filter, graphic EQ, convolution and so on). |

The **controls** beside them depend on the command. A filter has knobs and value fields for frequency, gain and Q; a graphic EQ has its curve; a convolution has its file. Drag a knob to turn it, or type a number into a value field. Hold Shift while dragging for fine adjustment (see [Keyboard shortcuts](Keyboard-shortcuts)).

When a line has a wrong value, its box says what is wrong.

## Choosing the presentation and the skin

<img src="skinshot_en_studio_dark_interfacemenu_submenu.png" width="420"><br><em>View > Interface</em>

The presentations and skins are under **View > Interface**.

* **Modern cards**, **Modern rows:** each has the five skins in its submenu. Ctrl+Alt+1 to Ctrl+Alt+5 change the skin within the current presentation.
* **Legacy editor:** the editor of the original Equalizer APO. The editor restarts when you switch to it or away from it.
* **Dark theme:** every skin has a dark and a light theme. The shortcut is Ctrl+Alt+D.
* **Knob gain range:** the value at the ends of a gain knob's travel. A smaller range makes fine settings easier with the knob.
* **Fullscreen graph:** hides the filter list and fills the window with the analysis graph.
* **Native title bar**, **Windows file dialog:** use the Windows ones instead of the editor's own title bar and file dialog.

## The five skins

A skin is more than a set of colors. Each of the five answers the question "what should the eye see first?" differently, so the knobs, the power button and the type mark differ in shape as well. For each skin the pictures show, in this order, a filter in the dark theme, the same filter in the light theme, and a graphic EQ in the dark theme.

### Studio Glass (the default)

<img src="skinshot_en_studio_dark_filter_normal.png" width="760">
<img src="skinshot_en_studio_light_filter_normal.png" width="760">
<img src="skinshot_en_studio_dark_graphiceq_normal.png" width="760">

**Intent.** The eye goes to the values and nowhere else. Color appears only where a current value is shown (the arc of a knob, the type mark, the border of the selected box); everything else has none.

**Look.** Boxes with rounded corners on a dark, plain background. A knob has no body, only an arc filled as far as its value. The color of a line follows its filter type: blue for peaking, mint for shelves, violet for low-pass and high-pass, pink for notch and all-pass. In a long list of filters the types can be told apart by color. A line that is off loses its color.

**For whom.** If you do not know which to pick, this one is a safe choice. It is the skin a new installation starts with.

### Precision Minimal

<img src="skinshot_en_minimal_dark_filter_normal.png" width="760">
<img src="skinshot_en_minimal_light_filter_normal.png" width="760">
<img src="skinshot_en_minimal_dark_graphiceq_normal.png" width="760">

**Intent.** The most lines on one screen, with no decoration.

**Look.** The font is monospaced, so the digits of numbers line up from line to line. There are no rounded corners and no shadows, and every line is one pixel wide. The colors are grays and a single accent; hover and off are shown by the brightness of the background alone. In place of a round knob there is a control that looks like a stack of horizontal lines. Of the five skins, its lines are the lowest.

**For whom.** People with very long configurations, or who prefer reading values as numbers and typing them.

### Stock Flat

<img src="skinshot_en_flat_dark_filter_normal.png" width="760">
<img src="skinshot_en_flat_light_filter_normal.png" width="760">
<img src="skinshot_en_flat_dark_graphiceq_normal.png" width="760">

**Intent.** Someone who sees it for the first time can use it without an explanation.

**Look.** It uses the parts you already know from other programs, in the shape you know them. The power control is a switch that slides sideways, buttons have a border, value fields are ordinary input fields. The one shape to learn is the knob, and it is kept simple: a thin circle and one pointer.

**For whom.** People who are not used to audio software, or who want a screen with no noticeable decoration.

### Hardware Rack

<img src="skinshot_en_rack_dark_filter_normal.png" width="760">
<img src="skinshot_en_rack_light_filter_normal.png" width="760">
<img src="skinshot_en_rack_dark_graphiceq_normal.png" width="760">

**Intent.** Someone who has worked with hardware audio equipment knows at once what each part means.

**Look.** Each line has the shape of one unit's front panel. Knobs have a body and tick marks, and values appear in green letters on a dark display. A small lamp at the left end of the box shows whether the line is on. The light theme is a cream-colored metal panel. The screen holds only parts that could be on a real unit's front panel.

**For whom.** People whose hands know mixers, amplifiers and rack gear. Of the five skins it has the most decoration.

### Signal Matrix

<img src="skinshot_en_matrix_dark_filter_normal.png" width="760">
<img src="skinshot_en_matrix_light_filter_normal.png" width="760">
<img src="skinshot_en_matrix_dark_graphiceq_normal.png" width="760">

**Intent.** In a configuration with many lines, color alone shows which lines are on and which have a problem.

**Look.** Everything is aligned to a grid and corners are square. Color is used for state only: green is on, amber is a caution, red is an error, and cyan marks the selection and values. No color is spent on decoration, so wherever a color shows, it is a state. A letter for the line's type stands before the number (`B1`, `G20`), and the power control is a key labeled `ON` or `OFF`.

**For whom.** People who manage large configurations with several channels and devices and need to scan their state at a glance.

## Why there is a modern editor when the Legacy editor exists

The Legacy editor is the same screen as the editor of the original Equalizer APO. People who know the original can go on using the screen they know. Keeping the original's look is its purpose, so it is deliberately not changed. It has no skins and no dark theme, and its font, title bar and buttons are the Windows defaults.

There are three reasons for a separate modern editor.

* **The features XT added needed a screen.** XT has commands the original did not have (MultiConvolution, Send, Dither, Velvet, Hilbert, subwoofer routing and others) and the VST3 bus settings. Their screens are made in the modern editor only: making the same screen twice, once per editor, leaves one behind or makes the two behave differently. In the Legacy editor some of the new commands therefore appear as a line of text without controls.
* **A long configuration was hard to see on one screen.** Modern rows lowered the height of a line, cards fold, and every line carries a type mark and a name that make a list easy to scan.
* **A wrong line was hard to find.** The modern editor says in the box of a line what is wrong with its value.

Both editors read and write the same configuration file. A configuration saved in one can be edited in the other as it is, so try both and keep the one you like.

## See also

* [The editor in the documentation](Documentation#the-editor): the analysis graph, VST panels, the file dialog
* [Keyboard shortcuts](Keyboard-shortcuts): every key and mouse action of the editor
* [Processing options](Processing-options): convolution and CPU options, troubleshooting options
