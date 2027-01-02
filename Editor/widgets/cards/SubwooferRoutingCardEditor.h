/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <optional>
#include <string>
#include <vector>

#include "SubwooferRouting/State.h"
#include "Editor/IFilterGUI.h"
#include "filters/subwooferRouting/SubwooferRoutingCommand.h"

class FileReferenceController;
class ReferenceCardView;
struct SubwooferRoutingCardState;
class FilterTable;
class QToolButton;

class SubwooferRoutingCardEditor : public IFilterGUI
{
	Q_OBJECT

public:
	SubwooferRoutingCardEditor(FilterTable* filterTable,
		const SubwooferRoutingCommand& command, const QString& configPath,
		unsigned deviceSampleRate, QWidget* parent = nullptr);

	SubwooferRoutingCardEditor(FilterTable* filterTable,
		const SubwooferRoutingCommand& command, const QString& configPath,
		unsigned deviceSampleRate, const QString& originalParameters,
		const QString& parseError, QWidget* parent = nullptr);

	void store(QString& command, QString& parameters) override;
	void setDeviceSampleRate(unsigned sampleRate) override;

protected:
	virtual void openFullEditor();

private:
	void loadCommand(const SubwooferRoutingCommand& command,
		const QString& parseError);
	void applyPreset(const std::string& presetId);
	void chooseProfileFile();
	void refreshCard();
	void showCard(const SubwooferRoutingCardState& card);
	QString resolvedProfilePath(const QString& writtenPath) const;

	FilterTable* filterTable = nullptr;
	QString configPath;
	unsigned deviceSampleRate = 0;
	SubwooferRoutingCommand::Form form =
		SubwooferRoutingCommand::Form::State;
	std::optional<subroute::SubwooferRoutingState> currentState;
	QString originalStatePayload;
	QString originalProfileParameters;
	QString profilePath;
	bool profileMissing = false;
	QString loadError;
	ReferenceCardView* view = nullptr;
	FileReferenceController* profileReference = nullptr;
	QToolButton* browseButton = nullptr;
	QToolButton* openButton = nullptr;
	QToolButton* presetButton = nullptr;
};
