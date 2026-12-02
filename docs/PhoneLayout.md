# Phone layout

The phone layout is a shell around the desktop Editor's document, list and
skins, active on Android and in the host preview; elsewhere nothing changes.

## The switch

`PhoneLayout::active()` (`Editor/phone/PhoneLayout.h`) is the only test: true
on Android (`Q_OS_ANDROID`) or after the host preview's
`PhoneLayout::setPreviewActive(true)`, set before any skin or window. Every
phone difference branches on it.

## Where the pieces live

| Piece | File |
| --- | --- |
| Switch and shared metrics (56 px app bar, 48 px targets, 52 px sheet rows, the 44 px field floor) | `Editor/phone/PhoneLayout.*` |
| Processing interface, preview and unavailable implementations, factory | `Editor/phone/ProcessingControl.*` |
| App bar (document name, undo, redo, processing pill, menu) and the processing banner | `Editor/phone/PhoneAppBar.*` |
| Bottom sheet, sheet rows, combo boxes routed to sheets | `Editor/phone/BottomSheet.*` |
| Message boxes asked as sheets (`question`, `critical`, `ask`) | `Editor/phone/PhoneMessage.*` |
| Graph bar (the folded analysis dock) | `Editor/phone/PhoneGraphBar.*` |
| Card editors that wrap or stack their rows | `Editor/phone/PhoneReflow.*` |
| Token helpers, the control height and the shared phone style sheet | `Editor/phone/PhoneStyle.*` |
| Window integration: shell, menu, document, skin, knob range, language and file sheets, graph dock, scroll bars | `Editor/MainWindowParts/MainWindow.Phone.cpp` |
| Reference rows (Include, Convolution, VST, Subwoofer routing) | `ReferenceCardView::setPhoneWidth`, one default for every skin |
| VST parameter sheet (the POSIX `VstParameterPanel.h` functions) and plug-in sheet (the phone's Locate) | `Editor/phone/VstParameterSheet.*`, `Editor/phone/VstPluginSheet.*` |

The shell's own widgets paint themselves from `SkinTokens`, so they follow
every skin and the Heritage presentation, which has no style sheet. The one
style sheet, `PhoneStyle::listSheet`, resizes existing widgets (card header
buttons, typed fields, the graph panel's fields); `SkinManager::applySkin`
appends it after the skin's sheet. Nothing branches on a skin id.

Other phone changes sit where the desktop code they replace lives, each
behind `PhoneLayout::active()`: the card header and its overflow sheet in
`FilterCardRow`, the filter picker sheet in `FilterTable::chooseFilterTemplate`,
the cards-only rule below 600 px in `FilterTable::effectiveRenderMode`, the
combo sheet in `SkinComboBox::showPopup`, no caption in `DialogChrome::attach`,
touch panning of the list in `MainWindow::addTab`, and the Open and Save as
sheets in `MainWindow.FileActions.cpp`.

## Control height

Every one-line control in card bodies and sheets (fields, combo boxes,
buttons, check boxes, the reference rows' actions, the parameter sheet's
steps and filter, the Save as name) has one height per skin:
`PhoneStyle::controlHeight()`, the active skin's
`ISkin::phoneControlMetrics` for the height of a line of its body text.
The default halves the padding a 44 px field left around that text: the
space above the text was (44 - text) / 2 plus about 4 px of the skin's own
padding and border, and half of it is kept above and below. That gives 36 px
for Studio, Flat and Minimal and 35 px for Rack. `PhoneStyle::holdSize`
holds a control at that height, border included, through its own style
sheet. The card header's controls (power, kind badge, chevron, overflow)
take the same height, and the header band is that height plus the margin
the skin gives the header's layout (2 px above and below, 4 px in Rack). The
margin moves into the buttons, so each tap area runs the band's full height
while the cap is drawn at the control height.

Matrix keeps its padding: its fields keep the 44 px content floor, and its
header band is one grid row (`rowHeight`, 36 px), the ON key filling it from
edge to edge. Heritage, the app bar, the graph bar and the sheets' list rows
do not use the control height.

## Rendering the gallery

Inside the build container, with a fresh `XDG_CONFIG_HOME`:

    QT_QPA_PLATFORM=offscreen QT_SCALE_FACTOR=2 XDG_CONFIG_HOME=<fresh dir> \
      ./build-host-editor/Editor --phone-shots <outDir>

`--shot-shell phone` (the default) writes, per skin and mode, `_main`,
`_graph`, `_menu`, `_cardmenu`, `_picker`, `_combo`, `_filesheet`, `_saveas`,
`_vstparams`, `_plugins`, `_plugins_empty`, `_plugins_error`, `_closed`,
`_message` and `_cards`; `_dark_states` per skin, `_vstparams_many` for
studio dark, Heritage `_main` and `_menu`, studio dark at 360 x 800, and
`shots.json`. Every scene is opened through the real widgets.
The run also prints `PHONE_CLIP`, `PHONE_SQUEEZE`, `PHONE_FIELD`,
`PHONE_ELIDE` and `PHONE_TITLE` lines for card widgets that pass an edge,
sit under their least width, are typed fields under the skin's control
height, show text cut or elided too far, or a card title elided. A header
icon button at least the header control height tall and wide (or the
narrowed chevron, its glyph plus 8 px each side) is not a squeeze: its least
width counts padding the cap never draws. The VST card
is staged loaded with preview stand-ins (`preview/PhoneShotsVst.*`).

With `PHONE_METRICS=1` in the environment the run also prints a
`PHONE_METRIC` line per card (the control height and the heights of its
header, buttons and fields), and `PHONE_CARDS_ONLY=1` renders only `_main`
and `_cards` per skin and mode.

`--shot-shell desktop --shot-size 1360x810` renders the desktop window.

## Not in stage 1

- Wiring the processing control: `createProcessingControl` returns an
  `UnavailableProcessingControl` on Android, and the banner's Set up and Open
  Shizuku signals are not connected.
- Picking files from device storage: the reference rows' Locate buttons
  (except the VST card's, which opens the plug-in sheet) and importing a
  configuration still open `QFileDialog`.
- The `SubwooferRoutingEditorDialog` (a 1360 x 810 window) is not offered; the other `QDialog` subclasses and the Custom...
  knob range input are desktop dialogs or left out.
- The Heritage legacy rows are frozen (docs/FilterListUiPolicy.md): they
  only pan by touch inside the shell.
- Touch panning was not tried on a device, and crossing 600 px while the
  window is open does not rebuild the list.
