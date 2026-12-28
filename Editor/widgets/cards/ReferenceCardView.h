/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	A reference card is the body of a command row whose subject is an external
	file the configuration points at: Include (a config file), Convolution /
	MultiConvolution (an impulse response) and VSTPlugin (a plugin library).
	SubwooferRouting joins them: its profile, linked as a file or embedded in
	the line, is edited in a window of its own the way a plugin's panel is.
	The reference is presented as a *named entity* - a primary name, the
	location as secondary metadata, the broken state as a visual transition of
	the item itself, and a recovery affordance (Locate) right at the error -
	not as a path-input form. See docs/skin-hooks.md ("Reference card hook").

	ReferenceCardView is the skin seam for that presentation: the host editor
	owns all behavior (path resolution, file dialogs, plugin lifecycle,
	import) and describes itself through ReferenceCardState; each skin
	supplies its own view subclass via ISkin::createReferenceCardView so the
	skins can answer with genuinely different structures, not palette swaps.
	The base class owns the one interaction every skin shares: the inline
	path editor (interaction is shared across skins; skins only restyle it).
*/

#pragma once

#include <QString>
#include <QStringList>
#include <QHash>
#include <QWidget>

class ElidedLabel;
class QAbstractButton;
class QLabel;
class QLineEdit;
class QStackedLayout;

// What a reference card points at. The views branch on the enum; the text
// referenceCardKindName gives is what the refKind dynamic property carries.
// Not FilterCardKind: that enum has one Convolution for Convolution and
// MultiConvolution, which the views tell apart, and spells the Subwoofer
// Routing kind "subwooferrouting" (audit #566 TD-118). Unknown, the default,
// takes every view's fallthrough branch and an empty refKind.
enum class ReferenceCardKind
{
	Unknown,
	Include,
	Convolution,
	MultiConvolution,
	Vst,
	Subwoofer
};

// "include", "convolution", "multiconvolution", "vst", "subwoofer"; empty for
// Unknown.
QString referenceCardKindName(ReferenceCardKind kind);

// One render state of a reference card. The host editor computes it (resolving
// the reference, probing the target) and hands it to setState whenever it
// changes; views render it and never mutate it.
struct ReferenceCardState
{
	ReferenceCardKind kind = ReferenceCardKind::Unknown;
	// Primary label: the plugin display name (VST, once the library loaded) or
	// the target file name (for "subwoofer", the profile's name).
	QString name;
	// Secondary metadata: where the reference points, in native separators.
	// For relative references this is the as-written parent (empty when the
	// file sits next to the config); for absolute ones the absolute directory.
	// Empty hides the location line.
	QString directory;
	// Fully resolved absolute path, for tooltips. May be empty while missing.
	QString fullPath;
	// The reference exactly as written in the config line; what the inline
	// path editor edits (so relative references stay relative).
	QString editText;
	// Short format token ("VST2", "VST3"); empty hides the badge.
	QString formatBadge;
	// The target could not be resolved (file not found / library not loaded).
	// The skins' required broken-state transition keys off this.
	bool missing = false;
	// Whether the target exists is not known yet: the question runs off the
	// UI thread (audit #467 TD-59, a path on a disconnected network drive
	// stalled the window) and its answer re-applies the state. While true,
	// missing is false and fullPath is empty; views draw it neither as broken
	// nor as confirmed, and nothing that needs the file is offered.
	bool checking = false;
	// The reference is an absolute path - a config portability hazard the
	// skins may badge.
	bool absolutePath = false;
	// The primary name is a click affordance (open panel for VST, jump to the
	// included config). Views must ignore it while missing or checking.
	bool nameClickable = false;
	// Measured facts about a resolved target, in display order (e.g. "100.0 ms",
	// "48000 Hz", "2 ch" for an impulse response). Views render these in their
	// own readout idiom; empty hides the readout.
	QStringList readout;
	// One-line status. Empty means the reference is healthy and quiet.
	QString statusText;
	enum class Severity
	{
		None,
		Warning,
		Critical
	};
	Severity statusSeverity = Severity::None;

	// The location as the containing prefix: the directory closed by its
	// trailing separator ("Surround\"). Views print this instead of the bare
	// folder name so the depiction keeps the real containment direction - the
	// folder holds the file; a bare name hanging off the file read as if the
	// folder were the file's child. Empty while directory is empty.
	QString locationPrefix() const;
};

bool referenceCardNeedsLocate(const ReferenceCardState& state);
QString referenceCardSeverityName(ReferenceCardState::Severity severity);

class ReferenceCardView : public QWidget
{
	Q_OBJECT

public:
	// Semantic roles for host-owned action buttons. The host creates the
	// buttons and owns their behavior (connections, enabled state); the view
	// owns their placement and may restyle them in its own language.
	enum class ActionRole
	{
		// Open the file dialog. Doubles as the Locate recovery entry while the
		// reference is missing; views surface it accordingly.
		Browse,
		// Jump to the target (open the included config in the editor).
		OpenTarget,
		// Copy the target into the config directory. The host toggles
		// visibility; views only place it.
		Import,
		// Open the plugin's own panel (VST).
		OpenPanel,
		// Auxiliary menu (VST embed toggle).
		Options,
		// Switch the card into inline path editing.
		EditPath,
		// A menu of ready-made targets (Subwoofer Routing's built-in presets).
		// It stays available while the reference is broken, because choosing
		// one is the repair; views place it right after OpenPanel and dress it
		// like their other worded actions.
		Preset,
		// The plug-in's parameters as a sheet (phone only; no skin places it,
		// the shared phone arrangement does).
		Parameters
	};

	explicit ReferenceCardView(QWidget* parent = nullptr);

	// Host wiring, called once after construction and before the first
	// setState, in display order.
	void addActionButton(ActionRole role, QAbstractButton* button);
	// An extra interactive control that is part of the reference grammar
	// itself (MultiConvolution's output-channel selector). Placement is the
	// view's decision.
	virtual void addLeadingWidget(QWidget* widget) = 0;
	// The VST card's bus instrument (VSTBusStrip): the Input/Output contract
	// selectors with their verdict readout. Mounted beside the plugin
	// identity - the card is wide and the strip lives in the row's horizontal
	// slack, to the right of the display and clear of the action buttons.
	// The default appends it to the content layout; each skin's view
	// overrides to seat it in its own geometry.
	virtual void placeBusStrip(QWidget* strip);
	// Told by the skin's prepareCommandRow that the view is the editor of a
	// Modern row (CommandRowInfo::inlineRow), after the view is mounted in
	// the row's body. One-way: a skin or mode switch rebuilds the row. The
	// default keeps the card arrangement; each skin's view that lays itself
	// out differently in a row overrides it.
	virtual void setInlineRow(bool inlineRow);
	// Told that the view sits in a phone-width card (PhoneLayout), once the
	// host has registered its buttons and placed its bus strip. The shared
	// default shows one arrangement for every skin, on a page of its own:
	// the name on a line of its own, elided in the middle; then the status
	// badge and the actions, wrapping onto further lines rather than eliding
	// a label; then the measured facts and the VST bus strip. The actions
	// keep their skin dress (the page carries the content page's object
	// name). Actions that open desktop windows (a plug-in panel, the
	// subwoofer editor, the VST options menu) are not shown. A skin with a
	// phone arrangement of its own overrides this.
	virtual void setPhoneWidth(bool phoneWidth);
	// The plug-in's own editor opens on the phone (Editor/phone/VstEditorView),
	// so the phone arrangement shows the OpenPanel action after all. Takes
	// effect with the next setState.
	void setPhonePanelOffered(bool offered);

	// Stores the state, lets the subclass apply it, and re-evaluates QSS
	// against the refreshed dynamic properties (refKind/refMissing/
	// refChecking).
	void setState(const ReferenceCardState& state);
	const ReferenceCardState& state() const;

	// Swap the card content for the shared inline path editor, seeded with the
	// as-written reference. Committing (or focus loss) leaves edit mode and
	// emits pathCommitted; Escape leaves without committing.
	void enterEditMode();

signals:
	// The primary name was activated (clicked) while nameClickable.
	void nameActivated();
	// The inline editor committed a new as-written reference.
	void pathCommitted(const QString& text);

protected:
	// Subclasses place the already-registered host button in their visual
	// structure; role ownership and shared state properties stay in the base.
	virtual void placeActionButton(ActionRole role, QAbstractButton* button) = 0;
	QAbstractButton* actionButton(ActionRole role) const;
	bool locateMode() const;

	// Apply the already-stored state to the subclass's widgets/painting.
	virtual void applyState(const ReferenceCardState& state) = 0;

	// The page the subclass builds its presentation into.
	QWidget* contentWidget() const;

	// Make widget act as the primary-name click affordance (the identity
	// opens the panel / jumps to the target). Emits nameActivated on
	// left-click while the state allows it and keeps the cursor honest;
	// every view's name label shares this plumbing.
	void installNameActivation(QWidget* widget);

	bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
	void editCommitted();

private:
	void updateSharedProperties();
	void leaveEditMode();
	void updatePhonePage();
	void dressPhoneAction(QAbstractButton* button);
	QWidget* restingPage() const;

	ReferenceCardState currentState;
	QStackedLayout* stack = nullptr;
	QWidget* content = nullptr;
	QLineEdit* pathEdit = nullptr;
	QWidget* nameActivationWidget = nullptr;
	QHash<int, QAbstractButton*> actionRegistry;
	bool committing = false;
	// The shared phone arrangement (setPhoneWidth); nullptr on the desktop.
	QWidget* phonePage = nullptr;
	ElidedLabel* phoneName = nullptr;
	QLabel* phoneBadge = nullptr;
	QLabel* phoneDetail = nullptr;
	QWidget* phoneActions = nullptr;
	bool phonePanelOffered = false;
};
