/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>
#include <vector>

#include "Editor/IFilterGUI.h"
#include "SendCardModel.h"

class AudioKnob;
class EditableValue;
class FilterTable;
class QComboBox;
class QLabel;
class QToolButton;
class QVBoxLayout;
class RoutingSectionHead;
class RoutingView;
class RoutingViewScroll;
class SegmentedControl;

// Modern card body for a "Send:" line, in two sections. The export module
// says where the channels go (the receiving endpoint, and whether they mix
// with its audio or replace it) and when (the latency on a knob, its default
// always beside it, and whether this device waits for the other). The
// channel mapping under it is the active skin's routing view: its sources
// are this line's channels (device and virtual), its targets the receiving
// endpoint's channels, and it folds down to one line (RoutingSectionHead).
class SendCardEditor : public IFilterGUI
{
	Q_OBJECT

public:
	SendCardEditor(FilterTable* filterTable, const QString& parameters, QWidget* parent = nullptr);

	void store(QString& command, QString& parameters) override;
	void setChannelFlow(const ChannelFlowAtLine& flow) override;
	void setDeviceSampleRate(unsigned sampleRate) override;
	// A routing section the user folded stays folded when the row is rebuilt
	// and when the file is opened again. Nothing is stored for a section the
	// user never touched; it is open.
	void loadPreferences(const QVariantMap& prefs) override;
	void storePreferences(QVariantMap& prefs) override;

private slots:
	void targetChosen(int index);
	void modeChosen(int index);
	void latencyTurned(int knobValue);
	void latencyTyped(double value);
	void latencyReset();
	void syncClicked(bool on);
	void routingEdited();

private:
	void loadEndpoints();
	void rebuildRoutingView();
	void updateRoutingSummary();
	void updateWarning();
	// Puts the line's latency on the knob, the value and the default legend
	// without writing the line.
	void showLatency();
	// Asks Windows for the sending endpoint's processing period, once per
	// endpoint and session.
	void requestPeriod();

	// The sending device's sample rate, which turns samples into time.
	double sampleRate() const;
	// The sending endpoint's processing period, as Windows reports it.
	double periodMs() const;
	// What the engine uses when the line gives no latency: two processing
	// periods of the sending device.
	double defaultLatencyMs() const;
	// The longest latency the engine accepts: the Send ring less the two
	// blocks it keeps in reserve (SendLinks::connect).
	double maximumLatencyMs() const;
	double effectiveLatencyMs() const;

	FilterTable* filterTable = nullptr;
	SendCardModel model;
	std::vector<std::wstring> rowSources;
	std::vector<std::wstring> ownChannels;
	unsigned ownSampleRate = 0;
	QString ownEndpoint;
	// 0 until Windows answered for ownEndpoint.
	double ownPeriodMs = 0.0;
	QString periodAsked;

	QComboBox* targetCombo = nullptr;
	SegmentedControl* modeSegment = nullptr;
	AudioKnob* latencyKnob = nullptr;
	EditableValue* latencyValue = nullptr;
	QLabel* latencyDefault = nullptr;
	QToolButton* syncButton = nullptr;
	QLabel* warning = nullptr;
	// The routing section's fold toggle and folded summary. Hidden while the
	// line has no endpoint, because then there is no routing view to fold.
	RoutingSectionHead* routingHead = nullptr;
	QVBoxLayout* routingLayout = nullptr;
	RoutingView* routingView = nullptr;
	// The sideways scroll around routingView: a board over a receiving
	// endpoint or a line with many channels is wider than the card.
	RoutingViewScroll* routingScroll = nullptr;
	// True once the user folded or opened the section, or a stored choice
	// was loaded.
	bool routingFoldChosen = false;
	bool updating = false;
};
