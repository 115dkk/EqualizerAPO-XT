# Phone layout

The phone layout is a shell around the same document, filter list and skins
the desktop Editor uses. It is active in the Android build and in the host
preview. On Windows and on desktop Linux nothing changes.

## The switch

`PhoneLayout::active()` (`Editor/phone/PhoneLayout.h`) is the only test. It
is true when the Editor is built for Android (`Q_OS_ANDROID`), or when the
host preview turned it on with `PhoneLayout::setPreviewActive(true)` before
it applied a skin and built the window. Every phone difference branches on
it; nothing branches on the platform or on the window size by itself.

## Where the pieces live

| Piece | File |
| --- | --- |
| Switch and shared metrics (56 px app bar, 48 px targets, 52 px sheet rows, 44 px fields) | `Editor/phone/PhoneLayout.*` |
| Processing interface, preview and unavailable implementations, factory | `Editor/phone/ProcessingControl.*` |
| App bar (document name, undo, redo, processing pill, menu) and the processing banner | `Editor/phone/PhoneAppBar.*` |
| Bottom sheet, sheet rows, combo boxes routed to sheets | `Editor/phone/BottomSheet.*` |
| Graph bar (the folded analysis dock) | `Editor/phone/PhoneGraphBar.*` |
| Card editors that wrap or stack their rows | `Editor/phone/PhoneReflow.*` |
| Token helpers and the shared phone style sheet | `Editor/phone/PhoneStyle.*` |
| Window integration: shell, menu sheet, document sheet, skin, knob range and language sheets, graph dock | `Editor/MainWindowParts/MainWindow.Phone.cpp` |

The shell's own widgets paint themselves from `SkinTokens`, so they follow
every skin and also the Heritage presentation, which has no style sheet. The
one style sheet, `PhoneStyle::listSheet`, resizes widgets that already exist
(card header buttons to 48 px, typed fields in card bodies to 44 px, the
graph panel's fields). `SkinManager::applySkin` passes it to
`SkinThemeData::applyToApplication`, which appends it after the skin's sheet
with the `@TOKEN@` sentinels substituted. Nothing in the shell branches on a
skin id.

Other phone changes sit where the desktop code they replace lives, each
behind `PhoneLayout::active()`: the card header and its overflow sheet in
`FilterCardRow`, the filter picker sheet in `FilterTable::chooseFilterTemplate`,
the cards-only rule below 600 px in `FilterTable::effectiveRenderMode`, the
combo sheet in `SkinComboBox::showPopup`, no caption in `DialogChrome::attach`,
and touch panning of the list in `MainWindow::addTab`.

## Rendering the gallery

Inside the build container, with a fresh `XDG_CONFIG_HOME`:

    QT_QPA_PLATFORM=offscreen QT_SCALE_FACTOR=2 XDG_CONFIG_HOME=<fresh dir> \
      ./build-host-editor/Editor --phone-shots <outDir>

`--shot-shell phone` (the default) writes, per skin and mode, `_main`,
`_graph`, `_menu`, `_cardmenu`, `_picker`, `_combo` and `_cards`, one
`_dark_states` picture per skin, Heritage `_main` and `_menu`, studio dark at
360 x 800, and `shots.json`. Every scene is opened through the real widgets.
The run also prints `PHONE_CLIP`, `PHONE_SQUEEZE` and `PHONE_FIELD` lines for
card body widgets that pass the list's right edge, sit under their least
width, or are typed fields under 44 px.

`--shot-shell desktop --shot-size 1360x810` renders the desktop window as
before the shell existed, for byte comparison.

## What stage 1 leaves out

- The Android processing implementation: `createProcessingControl` returns
  an `UnavailableProcessingControl` on Android, and the banner's Set up and
  Open Shizuku signals are not connected yet.
- File dialogs, message boxes, input dialogs and the `QDialog` subclasses are
  still desktop dialogs.
- The Heritage legacy rows are frozen (docs/FilterListUiPolicy.md): they
  only pan by touch inside the shell.
- Touch panning of the card list and the sheets was not tried on a device.
- Crossing 600 px while the window is open does not rebuild the list; the
  rows-or-cards decision is made when rows are built.
