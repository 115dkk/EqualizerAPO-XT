/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "SubwooferRoutingCardState.h"

#include "SubwooferRouting/Compiler.h"
#include "SubwooferRouting/Crossover.h"
#include "Editor/widgets/subwooferrouting/SubwooferRoutingStateReads.h"
#include "Editor/widgets/subwooferrouting/SubwooferRoutingUiState.h"
#include "Editor/widgets/subwooferrouting/SubwooferRoutingDefaults.h"
#include <limits>
#include <optional>
#include <QCoreApplication>
#include <QStringList>
#include <QtGlobal>

// The texts keep the context "SubwooferRoutingCardView" (the class that held
// them before) so the existing translations still apply.

namespace
{
QString firstDiagnostic(
	const subroute::ValidationResult& validation,
	subroute::DiagnosticSeverity severity)
{
	for (const subroute::ValidationDiagnostic& diagnostic
		: validation.diagnostics)
	{
		if (diagnostic.severity == severity)
			return QString::fromStdString(diagnostic.message);
	}
	return QString();
}

QString layoutLabel(const subroute::SubwooferRoutingState& state)
{
	int lfeChannels = 0;
	for (const subroute::PhysicalChannel& channel
		: state.layout.channels)
	{
		if (subwooferroutingeditor::isLfeChannelId(channel.id))
			lfeChannels++;
	}

	const int mainChannels =
		static_cast<int>(state.layout.channels.size()) - lfeChannels;
	return QStringLiteral("%1.%2").arg(mainChannels).arg(lfeChannels);
}

QString formatHz(double hz)
{
	const QString format = QCoreApplication::translate("SubwooferRoutingCardView", "%1 Hz");
	return format.arg(QString::number(hz, 'g', 5));
}
}

SubwooferRoutingCardState subwooferroutingeditor::summarizeProfile(
	const subroute::SubwooferRoutingState& state, unsigned deviceSampleRate)
{
	SubwooferRoutingCardState card;
	const subroute::ValidationResult validation =
		subroute::validate(state);
	card.valid = !validation.hasErrors();
	card.errorText = firstDiagnostic(validation, subroute::DiagnosticSeverity::Error);
	card.warningText = firstDiagnostic(validation,
		subroute::DiagnosticSeverity::Warning);

	card.layoutLabel = layoutLabel(state);
	card.profileName = QString::fromStdString(state.metadata.profileName);

	// The card summarizes the first speaker group with a high-pass and the
	// first bass path with a low-pass, each read the way the full editor's
	// row for it reads it (audit #348).
	for (const subroute::SpeakerGroup& group : state.speakerGroups)
	{
		const std::optional<double> highPassHz =
			subwooferroutingeditor::groupHighPass(state, group);
		if (!highPassHz.has_value())
			continue;

		card.highPassHz = *highPassHz;
		const std::optional<subroute::CrossoverRecipe> recipe =
			subwooferroutingeditor::groupRecipe(state, group);
		if (recipe.has_value())
			card.highPassSlope = QString::fromStdString(
				subroute::crossoverRecipeLabel(*recipe));
		break;
	}

	for (const subroute::Path& path : state.paths)
	{
		if (path.kind != subroute::PathKind::Bass)
			continue;

		const std::optional<double> lowPassHz =
			subwooferroutingeditor::pathLowPass(path);
		if (!lowPassHz.has_value())
			continue;

		card.lowPassHz = *lowPassHz;
		const std::optional<subroute::CrossoverRecipe> recipe =
			subroute::recognizeCrossover(path,
				subroute::BiquadType::LowPass);
		if (recipe.has_value())
			card.lowPassSlope = QString::fromStdString(
				subroute::crossoverRecipeLabel(*recipe));
		break;
	}

	for (const subroute::Path& path : state.paths)
	{
		if (path.kind != subroute::PathKind::SourceLfe)
			continue;

		bool routed = false;
		for (const subroute::OutputMatrixEntry& output
			: state.outputMatrix)
		{
			for (const subroute::OutputMatrixTerm& term
				: output.terms)
			{
				if (term.sourcePathId == path.id)
				{
					routed = true;
					break;
				}
			}
			if (routed)
				break;
		}

		card.sourceLfePreserved = routed;
		card.sourceLfeGainDb =
			subwooferroutingeditor::sourceLfeEffectiveGainDb(path);
		break;
	}

	card.headroomAuto =
		state.headroom.mode == subroute::HeadroomMode::Auto;
	if (!card.headroomAuto)
	{
		card.headroomTrimDb = state.headroom.manualTrimDb;
	}
	else
	{
		// With no selected device the trim is still worth showing: the
		// analysis barely moves with the sample rate (log sweep up to
		// Nyquist), so a 48 kHz estimate beats an "unavailable" dead end.
		// The UI state owns that rule, so the full editor and its response
		// graph show this same number.
		const std::optional<double> trimDb =
			SubwooferRoutingUiState(state, deviceSampleRate)
				.computedTrimDb();
		card.headroomTrimDb = trimDb.has_value()
			? *trimDb
			: std::numeric_limits<double>::quiet_NaN();
	}
	return card;
}

namespace SubwooferRoutingCardText
{
QString crossoverSummary(const SubwooferRoutingCardState& state)
{
	const bool hasHighPass = state.highPassHz > 0.0;
	const bool hasLowPass = state.lowPassHz > 0.0;

	if (hasHighPass && hasLowPass
		&& qFuzzyCompare(state.highPassHz, state.lowPassHz))
	{
		return formatHz(state.highPassHz);
	}

	QStringList parts;
	if (hasHighPass)
	{
		const QString format = QCoreApplication::translate("SubwooferRoutingCardView", "HP %1");
		parts.append(format.arg(formatHz(state.highPassHz)));
	}
	if (hasLowPass)
	{
		const QString format = QCoreApplication::translate("SubwooferRoutingCardView", "LP %1");
		parts.append(format.arg(formatHz(state.lowPassHz)));
	}
	if (parts.isEmpty())
		return QCoreApplication::translate("SubwooferRoutingCardView", "Full range");
	return parts.join(QStringLiteral(" / "));
}
}
