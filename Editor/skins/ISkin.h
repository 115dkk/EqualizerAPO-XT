/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	A skin is a self-contained visual identity. Beyond colour tokens it decides
	which QSS sheet to load and which Copy routing renderer to inject, so that
	each skin can present the same configuration with a genuinely different
	philosophy rather than only different colours. SkinManager owns the active
	ISkin and delegates to it; new skins are added by implementing this
	interface and registering an instance (see Skins.cpp).
*/

#pragma once

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QList>
#include <QMargins>
#include <QPolygonF>
#include <QRect>
#include <QSet>
#include <QString>
#include <QVector>

#include "Editor/SkinTokens.h"
#include "Editor/analysis/AnalysisMetric.h"
#include "Editor/skins/SpatialFieldState.h"
#include "Editor/widgets/CommandRowInfo.h"

class FilterPickerView;
class IRoutingRenderer;
class QAbstractFileIconProvider;
class QFileDialog;
class QPainter;
class QToolBar;
class QWidget;
class ReferenceCardView;
enum class ReferenceCardKind;

// One value object owns both halves of the type-badge treatment.  Keeping the
// stylesheet and pictogram ink together prevents a skin from changing one
// without the other.
struct BadgeTreatment
{
	QString qss;
	QColor ink;
};

// Interactive state for the list-level add/insert chrome: the trailing
// "add card" row (AddCardRow) and the first-boundary insertion seam
// (FilterInsertSeam). The widgets own all input handling; the skin only
// paints. label carries the widget's translated caption ("Add filter"); a
// skin may draw it in its own register or replace it with its own grammar.
struct ListChromeState
{
	bool hovered = false;
	bool pressed = false;
	bool focused = false;
	QString label;
};

// Snapshot of the GraphicEQ card's response plot handed to
// ISkin::paintGraphicEqPlot. GraphicEQPlotWidget owns the model and every
// input gesture (node drag, add/remove, selection, dB zoom/pan, keyboard);
// the skin owns every pixel. All positions are widget-local pixels, already
// mapped from Hz/dB, so a skin renders geometry without redoing the math.
struct GraphicEQPlotState
{
	// Full widget rect and the inner data area (labels live in the margins).
	QRect rect;
	QRectF plotRect;
	bool enabled = true;
	bool focused = false;
	// True in the 15/31-band layouts: node frequencies are fixed, and the
	// response reads as levels on fixed bands (skins may draw stems/bars).
	bool bandLocked = false;
	// The response curve sampled across plotRect, and the y of 0 dB (may lie
	// outside plotRect when the frame is panned away from it).
	QPolygonF curve;
	double zeroY = 0;
	// zeroY held inside plotRect: the base a stem, bar or fill grows from
	// when 0 dB is panned out of view. Computed here so the skins do not each
	// restate the clamp (audit #467 TD-49).
	double clampedZeroY() const
	{
		return qBound(plotRect.top(), zeroY, plotRect.bottom());
	}
	// Node handles in px, in node order; selection/hover index into this.
	QVector<QPointF> nodePositions;
	QSet<int> selectedNodes;
	int hoveredNode = -1;
	int focusedNode = -1;
	// Grid with prepared labels ("1k", "+6"); minor lines carry no label.
	struct GridLine
	{
		double pos = 0;
		QString label;
		bool major = false;
	};
	QVector<GridLine> vertical;
	QVector<GridLine> horizontal;
	// Cursor readout while the pointer is inside plotRect.
	bool cursorValid = false;
	QPointF cursor;
	QString cursorText;
};

// Snapshot of the analysis dock's response graph handed to
// ISkin::paintAnalysisGraph. EqGraphView owns the sampling, the axis fit and
// the cursor tracking; the skin owns every pixel. All positions are
// widget-local pixels, already mapped.
struct AnalysisGraphState
{
	// Full widget rect and the inner data area (labels live in the margins).
	QRect rect;
	QRectF plotRect;
	// Which quantity is on screen. Magnitude is the default, and the only one
	// where rising above zero is a danger state - see clipping below.
	AnalysisMetric metric = AnalysisMetric::MagnitudeDb;
	// The whole config's response sampled per px across plotRect, split
	// wherever the metric has no value at all. Magnitude always arrives as a
	// single segment; phase and group delay break inside a null, where a
	// reading would have to be invented. Never join two segments - a bridging
	// line claims the response passed through values it never had.
	QVector<QPolygonF> curves;
	// y of the metric's zero, and whether that zero lands inside plotRect.
	// Magnitude fits symmetrically so its zero is always visible; a group delay
	// that never goes negative can push it to the very edge.
	double zeroY = 0;
	bool zeroVisible = false;
	// zeroY held inside plotRect: the base a fill or bar grows from when the
	// zero lies at or past an edge. Computed here so the skins do not each
	// restate the clamp (audit #467 TD-49).
	double clampedZeroY() const
	{
		return qBound(plotRect.top(), zeroY, plotRect.bottom());
	}
	// The fitted value range, in the metric's own unit.
	double minimum = 0;
	double maximum = 0;
	// "dB", "deg", "ms". Present so a skin can compose its own typography
	// (upper case, an abbreviation) without knowing which metric is showing.
	QString unit;
	// Magnitude rose above 0 dB - the response can clip. Universal danger
	// semantics; skins should make the overshoot readable. Never set for phase
	// or group delay, where a positive value is ordinary.
	bool clipping = false;
	// Grid with prepared labels ("100", "1k", "+6"); minor lines carry none.
	struct GridLine
	{
		double pos = 0;
		QString label;
		bool major = false;
	};
	QVector<GridLine> vertical;
	QVector<GridLine> horizontal;
	// Footer caption, already formatted ("All - 48000 Hz"; channel only
	// while no analysis ran yet).
	QString channelText;
	// Prepared axis captions. A skin prints these rather than formatting a
	// number and appending a unit, so a new metric does not mean editing five
	// skins again. topValueText/bottomValueText caption the two ends of the
	// value axis ("+12 dB", "-12 dB"), spanValueText combines them
	// ("+12 / -12 dB"), and the footer texts caption the frequency axis ends
	// ("20 Hz", "20 kHz") - which are not always 20 Hz and 20 kHz, because the
	// upper end stops at Nyquist.
	QString topValueText;
	QString bottomValueText;
	QString spanValueText;
	QString leftFooterText;
	QString rightFooterText;
	// Pointer-driven readout: cursor position inside plotRect, the y of the
	// response under it, and the prepared "1.2 kHz  -3.4 dB" text.
	bool cursorValid = false;
	QPointF cursor;
	double curveYAtCursor = 0;
	QString cursorText;
	// Whether the column under the cursor has a value to mark: always under
	// magnitude, which floors instead of breaking; under phase and group
	// delay only where cursorText is not empty, because inside a null
	// curveYAtCursor is clamped into the pane and cannot be tested for it.
	// EqGraphView fills it so the skins do not each restate the condition
	// (audit #566 TD-105). False in a Resting call, with the other cursor
	// fields.
	bool hasReading = false;
	// Which part of the picture this call paints. The graph is drawn in two
	// parts so that a moving pointer costs only its own marks. Resting is
	// everything that is the same wherever the pointer is and whether or not
	// it is there at all. Pointer is everything else: the rule, the mark on the
	// response, the readout, and also what merely answers the pointer's
	// presence - a caption that yields to the readout belongs to Pointer in
	// both of its states, shown and withheld. While the pointer is over the
	// graph EqGraphView keeps the resting part as an image and paints the
	// pointer part over it on each move, so Resting followed by Pointer must
	// give the same pixels as All. Editor --analysis-pointer-test compares them
	// in every skin.
	//
	// A Resting call arrives with the cursor fields empty (cursorValid false).
	// A Pointer call arrives with or without a cursor and with curves empty -
	// the response's height under the cursor is curveYAtCursor, and the trace
	// itself is the one thing the pointer part must not draw. Nothing of the
	// resting part may be drawn after the pointer part in an All call: the
	// image lies under the pointer part, never over it.
	enum class Layer
	{
		All,
		Resting,
		Pointer
	};
	Layer layer = Layer::All;
	bool paintsResting() const
	{
		return layer != Layer::Pointer;
	}
	bool paintsPointer() const
	{
		return layer != Layer::Resting;
	}
	// Widget hover progress, 0..1, animated (150ms in / 110ms out).
	double hover = 0.0;
};

// Snapshot of a SegmentedControl handed to ISkin::paintSegmentedControl. The
// widget owns every bit of input handling and state; the skin only draws, which
// keeps repaints cheap and lets a theme switch restyle everything with one
// update() broadcast.
struct SegmentedControlState
{
	QRect rect;
	QStringList labels;
	int selectedIndex = 0;
	// Where the selection is right now, in index units. Equal to selectedIndex
	// at rest, somewhere between two indices while it travels. A skin that
	// slides an indicator reads this; a skin that simply fills the chosen cell
	// reads selectedIndex and ignores it.
	double selectionPosition = 0.0;
	int hoveredIndex = -1;
	int pressedIndex = -1;
	bool focused = false;
	bool enabled = true;
	// The axis the cells tile along, from ISkin::segmentedControlAxis. The
	// widget hit-tests with the same answer, so the cell the skin paints for an
	// option is the cell that answers the pointer for it.
	Qt::Orientation axis = Qt::Horizontal;
	// The options are a scale that rises with the index
	// (SegmentedControl::setRisingScale): on the vertical axis index 0 takes
	// the bottom cell; side by side the flag changes nothing.
	bool risingScale = false;

	// The cell a given index occupies. Fractional sizes are kept rather than
	// rounded, so the cells tile the control exactly instead of leaving a seam
	// that drifts with the size.
	QRectF segmentRect(double index) const;
	// The same tiling for any rect, option count and axis: cells side by side
	// (Horizontal) or stacked with index 0 on top (Vertical; on the bottom for
	// a rising scale). segmentRect and SegmentedControl's hit test both go
	// through it, so painting and input cannot disagree about where a cell is.
	static QRectF cellRect(const QRectF& rect, int count, Qt::Orientation axis, double index,
		bool risingScale = false);
};

// Snapshot of one VSTBusStrip format selector (the input or output half of a
// VST3 main-bus contract) handed to ISkin::paintVstBusSelector. The widget
// owns every bit of input handling (menu popup, keyboard, focus); the skin
// only paints.
struct VstBusSelectorState
{
	QRect rect;
	// False for the input selector, true for the output selector.
	bool output = false;
	// The role in two registers: the untranslated engraving token ("IN" /
	// "OUT") for the skins whose constitutions print hardware/board/terminal
	// markings, and the translated caption for the skins that speak the
	// user's language. Each skin picks one; both describe the same selector.
	QString roleToken;
	QString roleText;
	// The config grammar's layout token ("Auto", "Stereo", "7.1.4") - data,
	// never translated.
	QString layoutText;
	// The layout's fixed width; 0 while the layout is Auto.
	int channelCount = 0;
	bool enabled = true;
	bool hovered = false;
	bool pressed = false;
	bool focused = false;
	// The layout menu is currently open on this selector.
	bool menuOpen = false;
};

// A card field's name in the two registers VstBusSelectorState carries for
// its role: the untranslated engraving token ("MODULE") and the translated
// caption ("Module"). ISkin::fieldCaption picks the text for a caption a
// card places in front of a row of controls as a plain label (the Dither
// card's two chip rows), where no paint hook can make the choice.
struct FieldCaptionText
{
	QString token;
	QString caption;
};

// Snapshot of the VSTBusStrip around its two selectors, handed to
// ISkin::paintVstBusFrame: the optional ground panel, the joint between the
// input and output selectors (the signal direction), and the compact
// negotiation verdict readout. Painted before the selector children paint
// themselves.
struct VstBusFrameState
{
	QRect rect;
	QRect inputRect;
	QRect outputRect;
	// The gap between the selectors; where the direction mark lives.
	QRect jointRect;
	// The trailing readout area after the output selector.
	QRect verdictRect;
	// Compact verdict. Either a short word ("Rejected", "VST2") in
	// verdictText, or the negotiated pair in verdictInputText/-OutputText
	// (config grammar). The pair arrives split so each skin joins it with
	// its own direction mark - a baked-in arrow glyph would hand the joint
	// to font coverage instead of the constitution. All three empty hides
	// the readout.
	QString verdictText;
	QString verdictInputText;
	QString verdictOutputText;
	enum class Tone
	{
		Neutral,
		Success,
		Warning,
		Critical
	};
	Tone tone = Tone::Neutral;
	bool enabled = true;
	// What the fields above mean for the readout, resolved where the state
	// is built (VSTBusStrip::frameState) so the skins read the verdict
	// instead of re-deriving it. pairVerdict: the readout carries the
	// negotiated pair. hasText: it carries any words. showVerdict: there is
	// a readout area and something to show in it (words, or a tone alone:
	// the lamp-only verdict of an accepted explicit contract). lit: the
	// tone's lamp is on, a non-neutral tone on an enabled strip. toneToken:
	// the colour token the tone wears (success, warning, danger; mutedText
	// while Neutral), as a SkinTokens member so a skin reads it from the
	// tokens it was handed (tokens.*state.toneToken). A skin may still dress
	// a tone in another token; that choice is the skin's design.
	bool pairVerdict = false;
	bool hasText = false;
	bool showVerdict = false;
	bool lit = false;
	QString SkinTokens::* toneToken = &SkinTokens::mutedText;
};

// One slot cell of the VST channel fill (VSTSlotFillCell, in a rail or a
// joined block): the interactive cell assigning a config channel to one
// negotiated bus slot.
// Distinct from VstBusSelectorState on purpose - the bus selectors pick a
// LAYOUT, these cells pick a CHANNEL, and the two must not read as the same
// control (see the channel-fill section in docs/skin-hooks.md).
struct VstSlotFillCellState
{
	QRect rect;
	// False on the input rail (channel feeds the slot), true on the output
	// rail (slot writes the channel).
	bool output = false;
	// The slot's role in the negotiated layout, untranslated config grammar
	// ("L", "LFE", "RL", ...).
	QString roleToken;
	// The assigned channel ("SL", "7") or "-" while silent/discarded.
	QString valueText;
	// The "-" slot: silence into the plugin, or plugin output discarded.
	bool silent = false;
	// No explicit list on this side yet: the shown value is the engine's
	// implicit default. Skins render it quieter than a committed value.
	bool defaulted = false;
	// The committed value does not resolve into the channels selected at
	// this row; the engine would disable the plugin over it.
	bool missingChannel = false;
	bool enabled = true;
	bool hovered = false;
	bool pressed = false;
	bool focused = false;
	bool menuOpen = false;
	// The cell stands in a joined fill block (VstSlotFillArrangement::
	// JoinedBlockBelowBody): the block prints the role on its role line, so
	// the cell shows the channel alone across the whole column width it was
	// given (ISkin::vstSlotFillBlockColumnWidth). roleToken still carries the
	// role for the cell's accessible text.
	bool roleInBlock = false;
};

// The rail around the slot cells, painted before the cell children. The
// latch (the whole feature's fold affordance) belongs to the rail frame, NOT
// to the cell grammar: it must not look like one more channel dropdown.
struct VstSlotFillRailState
{
	QRect rect;
	bool output = false;
	// The cells' bounding area (empty while collapsed).
	QRect cellsRect;
	// The fold latch area on the input rail; null when the latch is absent
	// (single-rail cards do not fold).
	QRect latchRect;
	bool collapsed = false;
	bool latchHovered = false;
	bool latchPressed = false;
	bool latchFocused = false;
	bool enabled = true;
};

// How a VST card mounts its channel-fill rows, answered by
// ISkin::vstSlotFillArrangement. VSTCardEditor asks once, when the card is
// built; a skin switch rebuilds every row, so the answer never changes under
// a live card.
enum class VstSlotFillArrangement
{
	// Two rails bracketing the reference body (VSTSlotFillRail): the input
	// rail under the card header with the fold latch, the output rail under
	// the body. Every cell prints its own role.
	SplitRails,
	// One block below the body (VSTSlotFillBlock): the input row, the slot
	// roles and the output row together, with IN/OUT row captions and the
	// fold latch inside the block. The fill is auxiliary to the plugin, so it
	// comes after everything the body says.
	JoinedBlockBelowBody
};

// Geometry of the joined fill block in logical pixels, answered by the skin
// that paints it (ISkin::vstSlotFillBlockMetrics) so the shared widget holds
// no per-skin numbers. VSTSlotFillBlock::computeLayout turns it into rects.
//
// The block stacks, from the top: the heading line (HeadingLine latches
// only), then the input group and the output group. A group is a row of
// value cells plus its role line. While both rows hold the same slots and
// shareRoleLine is set, one role line sits between the rows and the columns
// align slot by slot. Otherwise each row has its own role line: above the
// row when rolesAboveRows is set, else on the side facing the other row
// (input roles under the input row, output roles over the output row).
struct VstSlotFillBlockMetrics
{
	enum class LatchPlacement
	{
		// The latch is a cell-height control at the block's left edge,
		// vertically centred on the expanded block.
		LeftColumn,
		// The latch is a heading line above the rows. It is shown whenever
		// the block is (a one-sided block keeps it as a plain heading, see
		// VstSlotFillBlockState::latchActive).
		HeadingLine
	};

	// Height of a value cell. A LeftColumn latch takes the same height.
	int cellHeight = 20;
	// Height of one role line, and the space between it and its row.
	int roleLineHeight = 12;
	int roleGap = 1;
	// Extra space between the input group and the output group when each
	// carries its own role line.
	int groupGap = 6;
	// Space between neighbouring cells of a row.
	int cellGap = 6;
	// The IN/OUT caption column at the left of the rows, and the space after
	// it. A width of 0 drops the captions.
	int captionWidth = 24;
	int captionGap = 6;
	// The space between the block's band and its content; the band starts at
	// the widget's left edge and ends where the content ends.
	QMargins padding = QMargins(8, 4, 8, 4);
	LatchPlacement latchPlacement = LatchPlacement::LeftColumn;
	// LeftColumn: the latch's width and the space after it. HeadingLine: the
	// heading's width and height, and the space between it and the rows.
	int latchWidth = 48;
	int latchHeight = 20;
	int latchGap = 10;
	bool shareRoleLine = true;
	bool rolesAboveRows = false;
};

// The joined fill block around its value cells, painted before the cell
// children (ISkin::paintVstSlotFillBlock). The cells paint themselves through
// ISkin::paintVstSlotFillCell with VstSlotFillCellState::roleInBlock set; the
// block paints the band, the row captions, the role lines and the latch.
struct VstSlotFillBlockState
{
	QRect rect;
	// The block's ground, trimmed to its content; null while folded (the
	// folded block is the latch alone).
	QRect bandRect;
	// The latch (LeftColumn) or the heading line (HeadingLine); null when the
	// block has no latch.
	QRect latchRect;
	// False when the latch area is a plain heading that does not fold (a
	// HeadingLine block with one side only). A LeftColumn block then has no
	// latch at all.
	bool latchActive = true;
	bool collapsed = false;
	bool latchHovered = false;
	bool latchPressed = false;
	bool latchFocused = false;
	bool enabled = true;
	// A row caption: the rect spans the caption column at the height of the
	// row's cells.
	struct Caption
	{
		QRect rect;
		bool output = false;
	};
	QList<Caption> captions;
	// One printed slot role: the rect spans the slot's column on its role
	// line. A shared line reports output false.
	struct Role
	{
		QRect rect;
		QString role;
		bool output = false;
	};
	QList<Role> roles;
};

// Snapshot of an AudioKnob's state handed to ISkin::paintKnob. The widget owns
// all input handling; the skin only paints.
struct KnobState
{
	int value = 0;
	int minimum = 0;
	int maximum = 0;
	// value mapped onto 0..1 (0 when the range is empty).
	double ratio = 0.0;
	// Gain-style knob: neutral at the range centre (12 o'clock). Skins should
	// render bipolar and unipolar knobs distinguishably.
	bool bipolar = false;
	// Centred text when non-empty (e.g. "3.2 dB"). Empty for promoted legacy
	// dials, which show their value in a separate spin box.
	QString valueText;
	bool enabled = true;
	bool hovered = false;
	bool dragging = false;
	bool focused = false;
};

// How AudioKnob turns pointer motion into value changes. The widget owns
// both gestures (Editor/widgets/AudioKnob.cpp); a skin only names the one
// its instrument is built for, and paints the instrument to match: a
// rotary knob turns by the angle the pointer sweeps about its centre, a
// rolling drum follows the pointer's vertical travel (KnobTravel::RangePixels
// for the whole range, Editor/widgets/KnobTravel.h; a painter that derives
// its surface travel from the same figure rolls under the pointer one to
// one). Neither moves on a press alone.
enum class KnobGesture
{
	Rotary,
	VerticalDrag
};

// What a skin promises about its controls. The gallery checks it on every
// capture; a skin that promises nothing is not checked.
struct SkinControlContract
{
	// Every cap, chip, combo, field and check-box frame shows its outline on
	// all four sides, and a lit outline has one colour on four sides.
	bool closedOutlines = false;
	// Height in px, outline included, of every cap inside the filter list.
	// 0 = no promise.
	int listCapHeight = 0;
};

// The phone layout's control metrics for a skin (docs/PhoneLayout.md),
// in logical pixels.
struct PhoneControlMetrics
{
	// True when one-line controls are held to control, border included; false
	// when they keep their own padding around a content floor of control.
	bool slim = true;
	// The height of every one-line control in card bodies and sheets and of
	// the card header's controls (power, kind badge, chevron, overflow),
	// border included. A control whose own font is taller is held at its
	// line height plus 4 instead.
	int control = 44;
	// The power switch's width at that height, and whether the skin draws it
	// as a pill: then its corner radius follows the held height.
	int powerWidth = 44;
	bool powerPill = false;
};

// What PhoneStyle measures on stand-ins under a card's object names and
// properties, in logical pixels.
struct PhoneControlProbe
{
	// The tallest line of the fonts the skin's sheet gives a card body's text
	// and value fields.
	int textHeight = 0;
	// The power switch as the skin's sheet sizes and draws it on the desktop.
	int powerWidth = 0;
	int powerHeight = 0;
	bool powerPill = false;
};

class ISkin
{
public:
	virtual ~ISkin() = default;

	// Stable identifier persisted in settings (e.g. "studio", "matrix").
	virtual QString id() const = 0;

	// Colour + metric tokens for the requested mode. The default resolves the
	// table SkinThemeData keeps for id(); the five shipped skins live there,
	// so they do not override this. An override reaches the painters and
	// skinChanged only: the application's QSS and palette are built by
	// SkinThemeData::applyToApplication from the table's tokens for id(), so
	// they never see it. HeritageSkin is the one override, and the one skin
	// that may: SkinManager::applyHeritage sets no sheet and the platform
	// palette, so nothing reads the table for it. It stays virtual because
	// heritage is outside the roster that table is keyed on (audit #422
	// TD-51).
	virtual SkinTokens tokens(bool dark) const;

	// The Copy routing renderer that matches this skin's philosophy. May be
	// nullptr, in which case the caller falls back to the legacy CopyFilterGUI.
	virtual IRoutingRenderer* routingRenderer() const = 0;

	// Paint a knob into rect. AudioKnob keeps all input handling (rotary drag,
	// wheel, keyboard) and delegates only the painting here. The default
	// implementation (ISkin.cpp) is the shared arc-knob rendering; it
	// deliberately ignores the hover/drag/focus state flags. Skins override
	// this to give knobs their own philosophy.
	virtual void paintKnob(QPainter& painter, const QRect& rect, const KnobState& state, const SkinTokens& tokens) const;
	// The height, from the box's top, of what paintKnob draws into a box of
	// that size in any state: the lowest row it paints plus 1. The phone
	// crops a knob's widget to it (AudioKnob::cropToInk). The default
	// measures it by painting every state (enabled and disabled, hovered,
	// focused and dragged, bipolar and unipolar, at the minimum, the middle
	// and the maximum, with and without a value text), so a skin need not
	// state it.
	virtual int knobInkHeight(const QSize& box, const SkinTokens& tokens) const;

	// The pointer gesture AudioKnob uses for this skin's knobs. Default:
	// Rotary, the gesture of every arc knob. A skin answers VerticalDrag when
	// its knob is a surface that rolls (minimal's register drum); the widget
	// then also rests a vertical-arrow cursor on it.
	virtual KnobGesture knobGesture() const;

	// THE HOOKS EVERY SKIN ANSWERS. cardFrameStyle/cardHeaderStyle,
	// paintAddRow, paintInsertSeam, paintGraphicEqPlot, paintVstBusSelector,
	// paintVstBusFrame and paintVstSlotFillCell are pure virtual (audit #422
	// S3): the surfaces that call them exist only in a skinned session, so a
	// neutral default was a painter no skin ever reached. HeritageSkin keeps
	// that neutral rendering; heritage mode never builds those surfaces, so it
	// never runs either. paintVstSlotFillRail is the exception: it serves the
	// default SplitRails arrangement, which no shipped skin answers any more,
	// so its neutral painter is the ISkin default.

	// Inline stylesheet for the modern card's frame (QFrame#FilterCardRow),
	// re-evaluated whenever the row's state changes. Each skin gives command
	// types its own frame treatment; the neutral answer (HeritageSkin) is
	// the shared token-driven chrome (uniform 1px border, plus the accent
	// rail when tokens.cardRailWidth > 0).
	virtual QString cardFrameStyle(const CommandRowInfo& info, const SkinTokens& tokens) const = 0;

	// Inline stylesheet for the card's header strip (QWidget#FilterCardHeader).
	virtual QString cardHeaderStyle(const CommandRowInfo& info, const SkinTokens& tokens) const = 0;

	// Inline stylesheet for the header's type badge (QLabel#FilterTypeBadge).
	// typeColor is the per-command-type colour from FilterCardModel. The
	// default is the shared OutlineOnly/filled treatment; skins override it
	// when their constitution reserves colour for other semantics (e.g.
	// matrix keeps traffic-light colours for status only and renders a
	// monochrome type cell).
	// badgeToken is the descriptor's monogram (the biquad type code for
	// Filter rows), which Studio folds onto its band families.
	virtual BadgeTreatment badgeTreatment(const CommandRowInfo& info, const QString& typeColor,
		const QString& badgeToken, const SkinTokens& tokens) const;

	// Called once when a command row or a command body editor is built, so a
	// skin can tag widgets with dynamic properties or attach extra chrome.
	// For modern card rows card/header/body are the frame, header strip and
	// body stack; for body editors that consult the hook themselves (the
	// Include/VST card editors and the legacy Include/VST rows) only body is
	// set. Default: no-op.
	//
	// tokens is passed like every other hook's. It was the one hook without it,
	// and all five skins reached for SkinManager::instance()->tokens() instead -
	// which works only because the singleton happens to hold the skin being asked.
	virtual void prepareCommandRow(const CommandRowInfo& info, QWidget* card, QWidget* header, QWidget* body,
		const SkinTokens& tokens) const;

	// Whether this skin can present the filter list in rows
	// (FilterTable::ModernRows): every line one row, no header strip, the
	// header's controls at the left of the line's editor or content. The
	// table never mixes rows and cards, so this is asked per table, not per
	// line; a row tells the skin's hooks it is one through
	// CommandRowInfo::inlineRow. Default: false, the list stays in cards.
	virtual bool supportsRowMode() const;

	// Painted decoration over the card frame's QSS background (rails, screws,
	// per-type markers). Runs after the frame's stylesheet background and
	// before child widgets paint. Default: no-op.
	virtual void paintCardChrome(QPainter& painter, const QRect& rect, const CommandRowInfo& info, const SkinTokens& tokens) const;

	// The row's left scope gutter: the indent margin left of the card frame,
	// which carries the channel-group rail and the If-block scope lane.
	// Return true to replace the shared default
	// (FilterCardRow's channelGroupStyle rail) for this row; the neutral
	// default paints nothing and returns false, so every skin stays
	// pixel-identical until it answers. size is the row widget's full size, and
	// info carries the lane geometry (cardLeft, laneCount, laneCenter).
	virtual bool paintScopeGutter(QPainter& painter, const QSize& size, const CommandRowInfo& info, const SkinTokens& tokens) const;

	// One channel-scope token in a card header (the "Channel:'s influence"
	// badges). Return true to replace ChBadge's shared chip painting; the
	// neutral default keeps it, so every skin stays pixel-identical until
	// it answers. virtualChannel marks a channel that is not one of the
	// device's (ChannelIdentity::isVirtual): a Copy-created name.
	virtual bool paintChannelBadge(QPainter& painter, const QRect& rect, const QString& channel,
		bool virtualChannel, const SkinTokens& tokens) const;

	// The glyph on a card header's power toggle. The shared glyphs were drawn
	// for an engaged cell: a white disc for "on", a black one for "off".
	// Return a null icon to keep them. The neutral default keeps them on dark
	// boards and inks the glyph on light ones (body ink on, muted off).
	virtual QIcon powerToggleIcon(bool enabled, const SkinTokens& tokens) const;

	// Layout policy for the If family's branch/tail rows (ElseIf/Else/EndIf):
	// true indents them with the block members (logicDepth) instead of at
	// their head's level, so a painted scope lane in the gutter passes them
	// visibly instead of dying behind their full-width faces. Default: true,
	// the answer of every skin that draws scope lanes; a skin that keeps
	// semantic indentation (branch rows aligned with their If head) answers
	// false.
	virtual bool logicSiblingsIndentAsMembers() const;

	// Whether a VST row keeps its Input/Output bus strip when the selectors
	// cannot be used at all (a plugin loaded as VST2 has no layouts to
	// choose). Default: true, the strip stays and draws its selectors
	// disabled, which is what every skin did before the question existed. A
	// skin whose rule is "what cannot be used is not shown" answers false;
	// the loaded format is still on the row (the reference card's format
	// badge) and a problem is still reported by the card's status line.
	virtual bool showsUnusableVstBusStrip() const;

	// The skin's promise about its controls (SkinControlContract). The
	// gallery measures it on every capture it saves, so a promise made here
	// is checked on rendered pixels. Default: no promise, nothing checked.
	virtual SkinControlContract controlContract() const { return {}; }

	// The phone layout's control metrics, given what PhoneStyle measured on
	// the skin's sheet. The default holds one-line controls and the header's
	// controls at a line of text plus 1 px of padding and 1 px of border
	// above and below, and keeps the power switch's desktop proportion
	// (docs/PhoneLayout.md).
	virtual PhoneControlMetrics phoneControlMetrics(const PhoneControlProbe& probe, const SkinTokens& tokens) const;

	// The persistent "add card" row at the end of the filter list (shared
	// insertion contract, docs/skins/README.md). The AddCardRow widget owns
	// input (click / Enter opens the filter picker anchored under the row) and
	// delegates all painting here; each skin answers with its own philosophy.
	// The neutral answer (HeritageSkin) is a token-driven ghost row: dashed
	// border, muted "+ <label>" caption, accent on hover.
	virtual void paintAddRow(QPainter& painter, const QRect& rect, const ListChromeState& state, const SkinTokens& tokens) const = 0;

	// The hover-only insertion seam above the FIRST card: a direct alternative
	// to that card header's "+" (both insert at the leading edge). The widget
	// is invisible at rest and only paints while hovered, so this hook never
	// changes a skin's at-rest gallery. The neutral answer (HeritageSkin) is a
	// thin accent line with a small "+" disc at the left edge.
	virtual void paintInsertSeam(QPainter& painter, const QRect& rect, const ListChromeState& state, const SkinTokens& tokens) const = 0;

	// The GraphicEQ card's response plot (GraphicEQPlotWidget) - the clean
	// install's first impression. The widget owns the model and all input;
	// the skin paints everything: ground, grid, labels, the response curve,
	// the node handles and the cursor readout. Each shipped skin answers with
	// its own instrument (form decided in paint code, not QSS); the neutral
	// answer (HeritageSkin) is a quiet token-driven rendering.
	virtual void paintGraphicEqPlot(QPainter& painter, const GraphicEQPlotState& state, const SkinTokens& tokens) const = 0;

	// The SpatialObjects card's field (SpatialFieldView): the listener from
	// above, the layout's speakers and the objects being rendered. The widget
	// owns the data; the skin paints all of it as its own instrument. The
	// neutral answer (HeritageSkin uses it) is a plain token-driven plan.
	virtual void paintSpatialField(QPainter& painter, const SpatialFieldState& state, const SkinTokens& tokens) const;

	// The analysis dock's response graph (EqGraphView): the whole config's
	// measured response. The widget owns sampling, axis fitting and cursor
	// tracking; the skin paints everything - ground, grid, labels, the
	// response trace, the clip emphasis above 0 dB and the cursor readout.
	// The default is a neutral token-driven rendering (also the heritage
	// look); each shipped skin answers with the same instrument family it
	// chose for the GraphicEQ plot. Every answer paints the part state.layer
	// names (AnalysisGraphState::Layer): the widget asks for the resting part
	// once and for the pointer part on every pointer move.
	virtual void paintAnalysisGraph(QPainter& painter, const AnalysisGraphState& state, const SkinTokens& tokens) const;

	// A row of mutually exclusive choices, all visible at once: the analysis
	// graph's metric, an all-pass section's order. The widget owns every bit of
	// input handling and hands over a finished state; the skin only draws.
	//
	// One control for both uses on purpose. Two visual conventions for "pick
	// one of these few" would be a second grammar to learn and a second thing
	// to keep consistent across five skins.
	//
	// The default (ISkin.cpp) is a token-coloured pill with the chosen cell
	// filled. A skin that slides an indicator should read
	// state.selectionPosition rather than state.selectedIndex, so a quick run
	// through three choices reads as one travelling mark instead of three
	// jumps.
	virtual void paintSegmentedControl(QPainter& painter, const SegmentedControlState& state, const SkinTokens& tokens) const;
	// Along which axis this skin lays out the options of a SegmentedControl that
	// has this many options. The widget asks before it hit-tests and puts the
	// answer in SegmentedControlState::axis, so the cells the skin paints are the
	// cells that answer the pointer. Horizontal (the default): cells side by side.
	virtual Qt::Orientation segmentedControlAxis(int optionCount) const;
	// The size this skin's part wants for these labels. An invalid size (the
	// default) keeps the widget's own: equal padded cells in a row.
	virtual QSize segmentedControlSizeHint(const QStringList& labels, const QFont& font) const;

	// One format selector of the VST bus strip (VSTBusStrip): the interactive
	// cell that names the input or output layout of a VST3 main-bus contract.
	// The widget owns the popup menu, keyboard and focus handling and hands
	// over a finished state; the skin only draws, each with its own
	// instrument (glass strip, terminal caption, pill chip, latch cap, board
	// cell). The neutral answer (HeritageSkin) is a token-driven strip: muted
	// role caption, the layout token in data ink, a channel count and a caret.
	virtual void paintVstBusSelector(QPainter& painter, const VstBusSelectorState& state, const SkinTokens& tokens) const = 0;

	// The text of a field caption a card prints as a label in front of a row
	// of controls. The same choice as paintVstBusSelector's role: a skin
	// whose constitution prints hardware, board or terminal markings answers
	// the engraving token, a skin that speaks the user's language the
	// translated caption, each in the case its own captions take. The style
	// stays the sheet's (the caption's object name). The neutral answer
	// (HeritageSkin, and any skin that does not answer) is the caption as
	// translated.
	virtual QString fieldCaption(const FieldCaptionText& text) const;

	// The strip around the two selectors: ground panel (if the skin mounts
	// one), the direction mark in the joint, and the compact negotiation
	// verdict readout. Runs before the selector children paint. The neutral
	// answer (HeritageSkin) is a painted arrow in muted ink plus the verdict
	// text behind a small tone lamp.
	virtual void paintVstBusFrame(QPainter& painter, const VstBusFrameState& state, const SkinTokens& tokens) const = 0;

	// The size one slot cell needs for its role token and channel, measured
	// with the fonts and paddings this skin's paintVstSlotFillCell draws
	// with, so the drawn text fits the cell the rail lays out. The height is
	// the rail's (VSTSlotFillRail::cellHeight). The default measures a 10px
	// role in the body face and a 12px channel in the mono face, the fonts of
	// Studio's cell and of the neutral cell (HeritageSkin); a skin whose cell
	// fonts or paddings differ answers for itself.
	virtual QSize vstSlotFillCellSize(const QString& role, const QString& value, const SkinTokens& tokens) const;

	// One slot cell of the VST channel fill: role engraving, the assigned
	// channel, and the dropdown cue, in a cell the rail sizes through
	// vstSlotFillCellSize. In a joined block (state.roleInBlock) the block
	// prints the role and sizes the cell through vstSlotFillBlockColumnWidth,
	// and the cell paints the channel alone. Each skin's cell reads visibly different
	// from its paintVstBusSelector; the neutral answer (HeritageSkin) has no
	// channel-count suffix, silent slots in muted strike ink and missing
	// channels in the danger tone.
	virtual void paintVstSlotFillCell(QPainter& painter, const VstSlotFillCellState& state, const SkinTokens& tokens) const = 0;

	// The rail under a row of slot cells plus the fold latch, for the
	// SplitRails arrangement. The latch is the feature's on/off fold and must
	// be a different affordance than the channel cells (the default draws a
	// small labelled toggle, not another dropdown).
	virtual void paintVstSlotFillRail(QPainter& painter, const VstSlotFillRailState& state, const SkinTokens& tokens) const;

	// How the VST card mounts its channel fill: the two split rails above, or
	// one joined block below the body (VstSlotFillArrangement). Default:
	// SplitRails, what every skin drew before the question existed. A skin
	// that answers JoinedBlockBelowBody also answers the three block hooks
	// below; the split-rail hooks above stay for the default.
	virtual VstSlotFillArrangement vstSlotFillArrangement() const;

	// The joined block's geometry for the current fold state, measured with
	// the fonts this skin's paintVstSlotFillBlock draws with. The default
	// is a neutral LeftColumn block sized for the neutral painter below.
	virtual VstSlotFillBlockMetrics vstSlotFillBlockMetrics(bool collapsed, const SkinTokens& tokens) const;

	// The width of one block column: room for the role on the role line and
	// for the channel in the value cell (painted with roleInBlock set). output
	// says which row the value belongs to, for a skin that prints a word for
	// the silence/discard value "-". A shared role line takes the wider of the
	// two rows' answers. The height is the metrics' cellHeight.
	virtual int vstSlotFillBlockColumnWidth(const QString& role, const QString& value, bool output,
		const SkinTokens& tokens) const;

	// The joined block around its cells: the band (if the skin lays one),
	// the row captions, the role lines and the latch. Runs before the cell
	// children paint. The default paints the captions and roles in muted ink
	// and the latch as a labelled toggle, like the neutral rail.
	virtual void paintVstSlotFillBlock(QPainter& painter, const VstSlotFillBlockState& state, const SkinTokens& tokens) const;

	// The "add filter" picker that matches this skin's philosophy. The caller
	// (FilterTable::chooseFilterTemplate) hosts the returned view in a
	// dropdown-style Qt::Popup container anchored at the add button, feeds it
	// the template entries and waits for entryChosen()/dismissed(). The
	// default (ISkin.cpp) is the neutral DefaultFilterPickerView: a search
	// field over one sectioned list. Ownership passes to the caller via the
	// usual QWidget parent mechanism.
	//
	// tokens is passed like every other hook's (audit #275 B1, the S3
	// treatment): the views these hooks build used to reach for
	// SkinManager::instance() in their constructors and paintEvents, which
	// works only while the singleton happens to hold the skin being asked.
	virtual FilterPickerView* createFilterPicker(QWidget* parent, const SkinTokens& tokens) const;

	// The reference-card body view for rows that point at an external file
	// (kind: "include", "convolution", "multiconvolution", "vst",
	// "subwoofer"). The host
	// editor owns all behavior and drives the view through
	// ReferenceCardView::setState; the view owns structure and presentation,
	// so each skin can answer the same reference with its own grammar instead
	// of a palette swap. The default (ISkin.cpp) is the neutral
	// DefaultReferenceCardView. Ownership passes to the caller via the usual
	// QWidget parent mechanism.
	virtual ReferenceCardView* createReferenceCardView(ReferenceCardKind kind, QWidget* parent,
		const SkinTokens& tokens) const;

	// Painted decoration over the custom title bar's QSS background (screws,
	// grid texture, glows - whatever the skin's constitution calls for).
	// Drawn by TitleBar::paintEvent after the stylesheet background and
	// before child widgets. Default: no-op.
	virtual void paintTitleBarChrome(QPainter& painter, const QRect& rect, const SkinTokens& tokens) const;

	// Dress the main toolbar in this skin's language. Called from
	// applyRedesignPreferences at startup and again on every skin or dark
	// switch, so implementations must be idempotent. A re-apply of the active
	// skin in the same mode is not a switch: SkinManager::applySkin returns
	// early, so it sets no sheet (no StyleChange reaches the toolbar or its
	// children) and emits no skinChanged, yet applyRedesignPreferences still
	// calls this hook. Whatever an implementation hides on a StyleChange it
	// must therefore restore here, not in that event. The default replaces the
	// legacy .ico action icons (the 2005-era document set) with the shared
	// modern stroke icons tinted by the text token and sets a scaled icon
	// size; skins override to re-tint, swap the icon language, set dynamic
	// properties their QSS targets, or attach painted chrome. The file
	// actions are identified by their .ui object names (actionNew,
	// actionOpen, actionSave).
	virtual void styleMainToolbar(QToolBar* toolBar, const SkinTokens& tokens) const;

	// Dress a non-native QFileDialog (FileDialogs::prepareFileDialog) in this
	// skin's language. The dialog's widget tree is assembled from primitives
	// the skin sheet already styles (tree/list views, header sections,
	// combos, buttons, scrollbars); this hook answers the parts QSS cannot
	// reach - the navigation tool buttons' icons, which QFileDialog seeds
	// from the platform style. Buttons are identified by Qt's internal
	// object names (backButton, forwardButton, toParentButton,
	// newFolderButton, listModeButton, detailModeButton). The default is the
	// shared modern stroke set tinted with the text token; skins override to
	// re-tint or swap the icon language, mirroring their styleMainToolbar
	// answer. The entry pictograms are not set here: SkinManager installs
	// fileIconProvider's answer right after this hook. Never called in
	// heritage mode (the dialog stays native there).
	virtual void styleFileDialog(QFileDialog* dialog, const SkinTokens& tokens) const;

	// The skin's provider for the file dialog's folder/file pictograms (a
	// SkinFileIconProvider), refreshed to tokens. The skin owns it and keeps
	// it for the life of the process: QFileDialog::setIconProvider stores the
	// pointer without taking ownership (QFileInfoGatherer holds it raw beside
	// its own default provider), so a provider that died with the call would
	// dangle in the dialog. The caller must not delete it. nullptr keeps Qt's
	// own provider, which is HeritageSkin's answer.
	virtual QAbstractFileIconProvider* fileIconProvider(const SkinTokens& tokens) const = 0;
};
