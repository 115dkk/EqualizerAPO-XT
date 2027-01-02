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
| Switch and shared metrics (56 px app bar, 48 px targets, 52 px sheet rows, the 44 px field floor, the card body margin, the bottom inset) | `Editor/phone/PhoneLayout.*` |
| Processing interface, preview and unavailable implementations, factory | `Editor/phone/ProcessingControl.*` |
| App bar (where the user is, undo, redo, processing pill, menu) and the processing banner | `Editor/phone/PhoneAppBar.*` |
| Bottom sheet, sheet rows, combo boxes and the resolution field routed to sheets | `Editor/phone/BottomSheet.*` |
| Message boxes asked as sheets (`question`, `critical`, `ask`) | `Editor/phone/PhoneMessage.*` |
| Graph bar (the folded analysis dock) | `Editor/phone/PhoneGraphBar.*` |
| Card editors that wrap or stack their rows | `Editor/phone/PhoneReflow.*` |
| Scrolling with a finger: every scrolling viewport, and controls that keep a drag | `Editor/phone/PhoneScroll.*` |
| The filter picker in the sheet: touch rows, finger scrolling on every list | `Editor/phone/PhonePicker.*` |
| Token helpers, the control height and the shared phone style sheet | `Editor/phone/PhoneStyle.*` |
| Window integration: shell, home and the files over it, menu, skin, knob range, language and file sheets, graph dock, scroll bars | `Editor/MainWindowParts/MainWindow.Phone.cpp` |
| Reference rows (Include, Convolution, VST, Subwoofer routing) | `ReferenceCardView::setPhoneWidth`, one default for every skin |
| VST parameter sheet (the POSIX `VstParameterPanel.h` functions) and plug-in sheet (the phone's Locate) | `Editor/phone/VstParameterSheet.*`, `Editor/phone/VstPluginSheet.*` |
| A plug-in's own editor: the view with its bar (`openVstEditorPanel`), the picture and its input, what fingers on it mean, where the picture stands | `Editor/phone/VstEditorView.*`, `VstEditorCanvas.*`, `VstEditorGesture.*`, `VstEditorViewport.*` |
| The screen on its side for a view that asks (`holdLandscape`, `releaseLandscape`) | `Editor/phone/PhoneScreen.h`, `AndroidPhoneScreen.cpp`, `PhoneScreenNone.cpp`, `ScreenBridge.kt` |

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
touch panning of the list in `MainWindow::addTab` (see 'Scrolling with a
finger' below), and the Open and Save as sheets in `MainWindow.FileActions.cpp`.

## Home and modules

The engine reads one file, the configuration folder's `config.txt`, and
reaches every other file through an `Include` card. The phone follows
that: `config.txt` is home, and any other file is a module opened over it.

At home the app bar shows the app's name, not the file's. That name never
changes and nothing can be done with it, so it says nothing there. In any
other file the bar shows an arrow and the file's name as the user wrote it,
the same name its Include card shows; the two are one button, and a tap
goes back to the file under it. The Back key does the same once the sheets
are closed and the graph is folded. A dot after the name, at home too,
stands for unsaved changes (the desktop tab's `*`).

The open files are a stack, with no tab bar and no list of open documents:

- An Include card's name or pencil, and Open in the menu, put a file on
  top (`MainWindow::load`).
- Going up closes the file on top (`MainWindow::phoneGoUp`). With unsaved
  changes the close asks first, and Cancel stays in the file.
- Opening a file that is already open goes back to it, closing what was
  opened over it (`MainWindow::phoneReturnTo`).
- The saved list of open files comes back as a stack with home at the
  bottom and the top file shown (`DocumentPaths::stackOverHome`).

A file that is not home sits at the bottom only when home was saved under
another name or is gone; going up from it loads home if the file is there,
and the arrow is not drawn if it is not.

## Control height

A card on a phone is drawn tighter than on the desktop: every one-line
control is a line of text with 1 px of padding and 1 px of border above and
below it, and nothing more.

Every boxed one-line control on the phone (in card bodies and sheets:
value fields, the knob cards' readouts, line edits, spin boxes, combo
boxes, buttons, icon buttons, chips, check boxes, the reference rows'
actions, the parameter sheet's steps and filter, the Save as name, a
picker's search field; in the graph panel: the source, channel and
resolution fields, stacked 6 px apart) has one height per skin,
`PhoneStyle::controlHeight()`:
the tallest line of the fonts the skin's sheet gives a card body's text and
value fields, plus 4 px. `PhoneStyle::controlMetrics` measures those fonts
on stand-ins under the card's object names and hands them to
`ISkin::phoneControlMetrics`, so each skin keeps its own number: 24 px for
Studio, Minimal and Matrix, 22 for Flat, 21 for Rack. A control set in a
taller face is held at its own line plus 4 px
(`PhoneStyle::controlHeight(widget)`). `PhoneStyle::holdControlHeight` holds
a control at that height, border included, with 1 px of padding above and
below whatever the skin's sheet gives it on the desktop.

The graph panel's resolution moves in powers of two. Its step buttons
would each be a third of the field's height, so on the phone the field has
none and a tap opens its values as a sheet (`BottomSheet::routeSpinBox`),
like a combo box.

The card header's controls (power, kind badge, chevron, overflow) take the
same height. The power switch keeps the proportion the skin gives it in the
desktop header (34, 40, 35, 37 and 53 px wide in Studio, Flat, Rack,
Minimal and Matrix); the chevron and the overflow are square. The header
band is that height plus the margin the skin gives the header's layout
(2 px above and below, 4 px in Rack): 28 px, 26 in Flat, 29 in Rack. The
margin moves into the buttons, so each tap area runs the band's full
height while the cap is drawn at the control height. A power switch the
skin draws as a pill (its desktop corner radius, read off a rendered
stand-in, is half its height; Flat's) keeps a radius of half the held
height, since a radius over half the height is not drawn at all. A long
title narrows the chevron to its glyph plus 8 px each side only where its cap is wider
than that, which no shipped skin's is.

A card body keeps `PhoneLayout::CardBodyMargin` (6 px) between the header
and its first control and between its last control (or knob) and the
card's bottom border; the skin's inset of the body and the editor's own
margins keep their sides only. A knob's widget ends under the lowest row
its skin paints in any state (`ISkin::knobInkHeight`, measured by painting
every state into the knob's box), and the skin still paints into the
uncropped box anchored at the top (`AudioKnob::cropToInk`), so the knob
looks as before and the margin is measured from what the row draws. The spacing between stacked controls, the
knobs, the fonts, Heritage, the app bar, the graph bar and the sheets'
list rows are as on the desktop.

## Sheets and the system bars

A bottom sheet's panel reaches the window's bottom edge, but its content
ends above the system bars there (Android's navigation bar):
`BottomSheet::layoutPanel` adds `PhoneLayout::bottomInset`, the window's
bottom safe-area margin, to the panel's bottom padding and counts the room
the sheet may take above it. The message sheets (`PhoneMessage`) are bottom
sheets too.

A sheet is a child of the window, so anything the window raises afterwards
would lie over it. Qt does that with a main window's dock separators when
they are 1 px wide (Rack, Minimal, Matrix): they are widgets, raised again
on every layout pass of the docks, and a pass under an open sheet (the
analysis reporting its peak to the graph bar) drew the separator's line
across the sheet. While it is open a sheet puts every other widget the
window raises back under itself (`BottomSheet::eventFilter`).

## Scrolling with a finger

Every viewport of the shell that scrolls (the card list, the sheets, every
list of the filter picker, the Send card's routing board) goes through
`PhoneScroll::enable`. It grabs Qt's mouse-button gesture, not the touch
gesture. Nothing in the shell takes touch events apart from the picture of a
plug-in's editor (see 'A plug-in's own editor' below), so Qt turns each touch
into mouse events, and only the mouse-button gesture holds a press back
until the finger rests or lifts, and sends the control a release far away
from it once a drag starts. Under the touch gesture, which the list and the
picker used before, the control under the finger got the press at once and
the release when the finger lifted. The list had scrolled along with the
finger, so the release landed on the same control: a scroll that started on
a power button toggled the filter, one that started on a card selected it,
one that started in the picker chose that filter, and a knob turned for the
first millimetres.

| | Qt's default | Android (`ViewConfiguration`) | Shell |
| --- | --- | --- | --- |
| Travel before a drag scrolls | 5 mm | 8 dp, about 1.3 mm | 2.5 mm |
| Fastest fling | 0.5 m/s | 8000 dp/s, about 1.27 m/s | 0.8 m/s |
| A resting finger's press reaches the control after | 0.25 s | 100 ms | 0.2 s |
| A tap on a moving list stops it without a click above | 66.5 mm/s | any speed | 20 mm/s |

So a finger that moves within 0.2 s scrolls, and the control it started on
sees nothing. A finger that rests first presses the control; if it then
moves, the drag still scrolls and the control's release lands far away, so a
button is not clicked and an item is not chosen. A tap clicks as before: the
held-back press and the release are sent together when the finger lifts. A
knob (`AudioKnob`), a grabbed node of the GraphicEQ graph and the handle of
a VST parameter slider call `PhoneScroll::claim` when the press reaches
them, and the scroller around them keeps still until the finger lifts, so a
finger that rests on a knob and then moves turns it in either knob gesture.

More things kept a scroll from being a scroll:

- `QAbstractScrollArea` starts no scroll from a slider (`canStartScrollingAt`),
  so that the slider takes the drag at once, and a knob is a `QDial`. A
  scroll that started on a knob turned the knob and left the list where it
  was. The shell's viewports answer the scroll's start for sliders as Qt
  does for any other spot (`ScrollStart`).
- Qt judges a drag's direction once, when the finger has travelled the
  start distance, and gives the scroll up for the rest of the touch when that
  first stretch went more sideways than up or down and the list cannot
  scroll sideways (`QScrollerPrivate::moveWhilePressed`). A thumb often
  starts a scroll so. The list then stayed put however far the finger went,
  and after the press delay the press reached the card or the row under the
  finger. Android starts a vertical list on vertical travel alone. A list of
  the shell that scrolls only up and down reports a sideways range of a
  quarter pixel, too small to move it, and the scroller never overshoots
  sideways (`ScrollStart`, `PhoneScroll::SidewaysRange`). A press on a slider
  that lies sideways (a VST parameter), or inside a viewport that scrolls
  sideways within the list (the Send card's routing board), keeps Qt's rule,
  since a sideways drag there is meant for that control.
- The card list started a drag and drop when a pressed card's header moved
  a few pixels (`FilterTable::mouseMoveEvent`). A finger that rested on a
  header for the press delay and then moved started one before the scroll
  did, and Qt hands a drag on Android to the system's drag and drop
  (`QAndroidPlatformDrag`), which keeps the finger until it lifts: the list
  stopped under the finger, and the card could land elsewhere. On a phone the
  card list starts no drag; a card moves from its overflow sheet (Move up,
  Move down).
- The filter picker readied only its item views for a finger. Minimal's
  picker is a plain scroll area and Matrix's a board that paints its own
  cells, so neither scrolled under a finger, and both chose an entry on the
  press, the drop-down habit of the desktop: a finger that tried to scroll
  chose the entry it landed on. `PhonePicker::prepare` gives every scroll area
  of a picker the finger scroller and puts a picker without one in a scroll
  area of its own: the Matrix board grows its cells to 48 px on a phone and
  is then taller than a short sheet, and it still fills a taller one. On a phone Minimal and Matrix act where the finger lifts, on the entry
  or the bus it pressed; a rest followed by a scroll then chooses nothing,
  because the scroller sends the release far away.
- Qt turns a press into a double-click when it comes within the double-click
  interval of the previous press in the same window, wherever it lands: it
  checks the distance only on mouse moves between the two, and a finger that
  lifts and lands elsewhere makes none. The widgets then never see that
  press and get a double-click, which a scroller does not take for a press.
  So a flick that came soon after a tap did not scroll, and the double-click
  went to what lay under the finger: the picker chose the row, a knob went
  back to its default. Inside a scrolling viewport the shell turns every
  double-click from a touch back into the press, so the scroller can take
  the touch (`DoubleTapGuard`). The touch is a double tap only when the
  previous touch was a tap, this one lands within a touch target (48 px) of
  it, as Android's `GestureDetector` decides. The press the scroller then
  hands to the widget, when the finger lifts or after the press delay, goes
  to it as the double-click, and the release follows, as from a mouse. A
  routing cell, which toggles on a press and opens its editor on a
  double-click, so toggles once; a touch that turns into a scroll before
  the scroller hands anything over stays a scroll.
  So a scroll that starts right after a tap beside it scrolls, and two taps
  on a knob still reset it.

A list pulled past its end bounces back. Qt shows the pull and the bounce by
moving the viewport itself (`QAbstractScrollArea::event`), and Qt keeps the
pixels already drawn only for a widget that is opaque and that nothing
overlaps (`QWidgetPrivate::moveRect`). The viewport is neither, so every
frame of a pull and of its bounce drew the whole list again: on a 600 dpi
phone a pull past the top of the card list took 28 to 29 ms a frame, against
20 ms for a drag in the middle of the list. In a scroll area the shell moves
the area's own widget by the overshoot instead, as every other scroll does,
and the viewport stays where it is (`ContentOvershoot`). The scroller reads
the finger in the viewport's coordinates, so while Qt moved the viewport the
finger seemed to travel less by what the viewport had moved, and Qt's
resistance of 0.5 gave a pull of a third of the finger's travel. The shell
sets that third as the resistance, and a pull goes as far as before. On the
same phone a pull past the top now takes 17.7 to 18.9 ms a frame. Item views
(the lists of the filter picker) keep Qt's way.

What this leaves:

- A press that acts at once still acts after a 0.2 s rest: a combo box opens
  its sheet, and the routing board's add and remove controls act on press.
- A VST parameter slider that a finger drags sideways at once follows from
  0.2 s on: the sheet cannot scroll sideways, so Qt gives the drag up, and the
  held-back press reaches the slider when the delay ends. Before, the slider
  took any drag at once, a vertical one included.
- A drag that starts on the Send card's routing board scrolls the board when
  it goes sideways and the list when it goes up or down. Earlier versions of
  this page said a vertical drag there left the list alone; the touch check
  shows that it scrolls the list.
- Distances are in metres of the screen as Qt measures it
  (`QScreen::physicalDotsPerInch`), so a device that reports a wrong
  physical size scrolls at other distances.

`--phone-touch-check` drives these cases with synthetic touches on a card
column (power buttons and knobs, in a rotary and in the vertical knob
gesture), a list scrolled per pixel under a search field like the picker's,
and a real sheet: a quick drag across a control, a rest and then a drag, a
tap, a drag soon after a tap elsewhere, a tap on a flinging list, a rest on
a knob and then a turn, and a double tap on a knob. It then opens each
skin's own picker in the real sheet through `PhonePicker::prepare` (a tap,
a drag, a drag whose first move goes a little sideways, a rest and then a
drag), and the main window's card list with thirty filters and a Send card
(a rest on a card's header and then a slow drag, a sideways start, a pull
past the top and the bounce back, a sideways and a vertical drag on the
routing board). The card column also
gets the sideways start, a scroll that starts right after a tap beside
it, and a double tap, quick and with the second tap held, on a cell that
acts on a press and on a double-click. Last, it loads a card with a knob and a
two-way switch in every skin: the switch must be tall enough for its words and
stand level with a knob on the same line. The check's screen measures 2.5 mm as 5 px, about a third of a phone's
16 px, so for the header drag it lowers Qt's drag distance in the same
proportion, giving the card's drag the head start it has on the phone:

    QT_QPA_PLATFORM=offscreen:configfile=Editor/preview/android-screen.json \
      XDG_CONFIG_HOME=<fresh dir> ./build-host-editor/Editor --phone-touch-check

Each scenario prints a `PHONE_TOUCH ok` or `PHONE_TOUCH FAIL` line, and the
tool exits with 1 when one failed. The `android.yml` workflow builds the host
Editor and runs this check in its Linux host job (x86_64) on every pull
request. With `--touch-gesture` the column and the
list grab the touch gesture with Qt's defaults instead, the shell's setup
before `PhoneScroll`; the scenarios that drag across a control fail then.

## A plug-in's own editor

The engine host can show the editor window of a Windows plug-in as pictures
(`VstEditorSource` in `Editor/widgets/cards/VstEditorPanel.h`). Where the
card's backend says so (`VstCardBackend::editorAvailable`), the VST card
offers Open panel beside Parameters, and a tap on the plug-in's name opens
the editor instead of the parameters. `VstEditorView` covers the window as a
sheet does. Its bar holds the way back with the plug-in's name, Keyboard and
Parameters, and Fit to screen while the picture is zoomed. That button
stands before the other two, so they stay where they are when it appears.

An editor wider than tall, as most are, turns the window to landscape as
soon as its size is known and hides the system bars until a swipe from the
edge (`PhoneScreen`, `ScreenBridge.kt`). Closing the view gives back the
orientation the window had asked for before, and the bars. A tall editor
leaves the window as it is. In a window wider than tall, turned by the view
or by hand, the bar stands down the left side without the name, so the
picture gets the whole height.

The picture is asked for at twice the plug-in's own size on a screen with a
pixel ratio of 2 or more, and at its own size otherwise. It starts fitted:
all of it, centred, at most 2 device pixels per canvas pixel. A drawing made
for a mouse has controls 10 to 20 px tall, so zooming has to be easy and must
never turn a knob:

| Fingers | What the plug-in gets |
| --- | --- |
| One finger | The left button, where the finger landed. The press is held back for 60 ms or 6 px of travel, since a second finger may follow. A drag goes on outside the picture |
| Two fingers | Nothing. The picture zooms (from fitted to 4 device pixels per canvas pixel) and pans with them |
| A second finger during a drag | The button is released where it was last sent; then the two fingers zoom |
| A tap with two fingers, both down and up within 250 ms and moved less than 12 px | A right click between them |

After two fingers nothing is sent until every finger is up. While the two may
still be a tap the picture keeps still, so a zoom starts after 12 px of
travel or 250 ms. A tap whose second finger lands after the first has already
pressed is a click and no right click. A mouse maps directly, its wheel
included.

The picture stays inside the editor's edges, and the canvas pixel in the
middle of the view stays there when the phone is turned. A menu that opens
past the editor's edge makes the canvas larger. The picture then moves just
far enough to show the menu's end, without pushing the pressed spot out of
view, and goes back when the menu closes. It waits for the finger to lift:
moved under a finger, the plug-in would see a drag to another entry.

Keys reach the plug-in only while the bar's Keyboard is on: text as it is
committed, and Backspace, Enter, Tab, Escape, the arrows, Delete, Home and
End as keys. Back puts the keyboard away first and then closes the view.
With the keyboard away Escape closes the view too. No key reaches a shortcut
of the window underneath.

`VstEditorGesture` and `VstEditorViewport` know neither Qt nor the time, and
`EditorLogicTests` pins their rules. The touch check drives them through the
view (the `editor_` scenarios).

## Rendering the gallery

Inside the build container, with a fresh `XDG_CONFIG_HOME`:

    QT_QPA_PLATFORM=offscreen QT_SCALE_FACTOR=2 XDG_CONFIG_HOME=<fresh dir> \
      ./build-host-editor/Editor --phone-shots <outDir>

`--shot-shell phone` (the default) writes, per skin and mode, `_main`,
`_module`, `_graph`, `_menu`, `_cardmenu`, `_picker`, `_combo`, `_resolution`,
`_picker_search` (not Matrix, whose picker has no search field),
`_filesheet`, `_saveas`,
`_vstparams`, `_plugins`, `_plugins_empty`, `_plugins_error`,
`_vstcard_windows`, `_vstparams_windows`, `_vstcard_windows_unavailable`,
`_plugins_kinds`, `_plugins_consent`, `_plugins_unpacking`,
`_plugins_storage`, `_closed`, `_message`, `_cards`, the app's own update
(`_main_update` and `_menu_update` with an update waiting, then the update sheet as
`_updates_uptodate`, `_updates_available`, `_updates_downloading`, `_updates_ready`,
`_updates_permission` and `_updates_failed`, staged by `preview/PhoneShotsUpdates`);
`_dark_states`
per skin, `_vstparams_many` and `_vstparams_many_search` for studio dark, Heritage `_main` and `_menu`,
studio dark at 360 x 800 (`_main`, `_plugins_consent` and `_cards`), and
`shots.json`. Every scene is opened
through the real widgets.
The plug-in scenes for Linux and Windows plug-ins stage the library's
states (`PhoneShotsVst::setProgress`, `failImport`, `setWindowsPlugin`):
`_plugins_kinds` lists one plug-in of each kind with the Windows one
checked, `_plugins_consent` is the question before the runtime is unpacked
(426232451 bytes, so 427 MB), `_plugins_unpacking` the sheet at 39 % and
`_plugins_storage` the sheet after unpacking ran out of storage.
Besides the ordinary plug-in (`No`), `setWindowsPlugin` stages the card
of a Windows plug-in in two states. `Editable` is the card once the
Windows engine host has opened an edit session: `_vstcard_windows` shows
it on the main view, loaded and with its Open panel and Parameters actions,
the `_editor_` scenes the plug-in's own editor (opening, fitted, with a list
open past its lower edge, on its side, zoomed with two fingers, failed; the
stand-in plug-in is `preview/PreviewEditorSource`), and
`_vstparams_windows` the parameter sheet that action opens, with a
reverb's parameters as that host reports them (the plug-in's own text for
each value with its unit, a long text that elides, and one read-only level
shown muted with nothing to press).
`Unavailable` is the card when the edit session could not open:
`_vstcard_windows_unavailable` shows its quiet line and no Parameters
action. The run fails unless the consent is asked exactly once for one
import (a second report of the same state comes while the question is
open), the answer No drops the import, the card with an edit session
offers Parameters and the one without does not, and the sheet has one
slider per writable parameter, none for the read-only one, and every value
the host gives text for shows that text and its unit.
The sample is home (`config.txt`) with a module beside it
(`bass-boost.txt`); `_module` opens the module from its Include card, and
the run fails unless the app bar's arrow and the Back key each lead back
to home and close it. Last of all the run saves home under another name
and fails unless the bar then names that file and its arrow opens
`config.txt` again.
The run also prints `PHONE_CLIP`, `PHONE_SQUEEZE`, `PHONE_FIELD`,
`PHONE_ELIDE` and `PHONE_TITLE` lines for card widgets that pass an edge,
sit under their least width, are typed fields under the skin's control
height, show text cut or elided too far, or a card title elided. A header
icon button at least as tall and wide as its cap (or the narrowed chevron,
its glyph plus 8 px each side) is not a squeeze: its least width counts
padding the cap never draws.

Two more checks hold the rule everywhere. `PHONE_TALL` lists, in every
scene, a boxed one-line control taller than its control height (a header
button by the cap it draws). Not listed, each for its reason: the app
bar's own controls and the collapsed graph bar (shell chrome on their own
metrics, 56 and 48 px), the rows of list sheets with what they carry (list
rows, not boxed controls), a line edit's own action buttons (part of the
field; listed only when one sticks out of its field, as the skins' tool
button minimum made the clear button hang under a one-line field), the Heritage presentation (the old rows, not phone controls) and
multi-line controls. `PHONE_SQUARE` lists a card header's power switch the
skin draws as a pill whose rendered cap shows a square corner.

A run that fails says why in a `PHONE_FAIL` line on standard output (the
product log writes wide characters to stderr, and a stream that has taken
wide output drops the narrow output sent to it afterwards).

`PHONE_COVERED` lists, in every scene with an open sheet, a widget of the
window stacked above the sheet after the window has laid its docks out
again.

The phone's sample is `config.txt`, the file the analysis starts from, so
the graph bar's peak and the graph come from a real run. `_main` waits for
the first result and `_graph` for the one unfolding starts; the run fails
if none arrives.

`--shot-inset <px>` renders studio dark once more with a bottom inset of
that many px standing in for Android's navigation bar, as `_inset<px>`
scenes (`studio_dark_inset48_cardmenu`, `_plugins`, `_vstparams`,
`_picker` and the rest of the gallery). Every scene with an open sheet then
prints a `PHONE_INSET` line for a control of the sheet that shows inside
the inset. The VST card
is staged loaded with preview stand-ins (`preview/PhoneShotsVst.*`).

With `PHONE_METRICS=1` in the environment the run also prints a
`PHONE_METRIC` line per card (the control metrics, the heights of its
header, buttons, fields and frame, and the gaps above its highest and under
its lowest body control), and `PHONE_CARDS_ONLY=1` renders only `_main` and `_cards` per
skin and mode.
`PHONE_PLUGINS_ONLY=1` renders `_main`, `_cards` and the scenes of Linux and
Windows plug-ins.

Qt for Android reports a logical DPI of 72 where Windows and the host
report 96, and a widget resolves point sizes at its screen's logical DPI,
so without `Editor/widgets/PointSizeDpi` every text on the device came out at
three quarters of the gallery's size. To render what the device draws,
describe Android's screen to the offscreen platform and leave out
`QT_SCALE_FACTOR`:

    QT_QPA_PLATFORM=offscreen:configfile=Editor/preview/android-screen.json \
      XDG_CONFIG_HOME=<fresh dir> ./build-host-editor/Editor --phone-shots <outDir>

The tool then installs the same fix as the device, and its pictures match
the default run's except for numbers that change from run to run (a file's
time in the file sheets, Init and CPU in the graph panel). A text that comes
out smaller in this run was sized without the fix.

`--shot-shell desktop --shot-size 1360x810` renders the desktop window; with
`PHONE_METRICS=1` it prints the same `PHONE_METRIC` lines for the desktop
cards.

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
- Crossing 600 px while the window is open does not rebuild the list.
