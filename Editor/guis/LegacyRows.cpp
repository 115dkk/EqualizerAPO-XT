/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2014-2017  Jonas Thedering
    Copyright (C) 2026 115dkk

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include "LegacyRows.h"
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include "Editor/FilterTable.h"
#include "filters/ExpressionCommand.h"
#include "CommentFilterGUI.h"
#include "filters/IncludeCommand.h"
#include "IncludeFilterGUI.h"
#include "DeviceFilterGUI.h"
#include "ChannelFilterGUI.h"
#include "StageFilterGUI.h"
#include "PreampFilterGUI.h"
#include <filters/PreampCommand.h>
#include "BiQuadFilterGUI.h"
#include <filters/BiQuadCommand.h>
#include "filters/DelayCommand.h"
#include "DelayFilterGUI.h"
#include "filters/CopyCommand.h"
#include "CopyFilterGUI.h"
#include "filters/GraphicEQCommand.h"
#include "GraphicEQFilterGUI.h"
#include "filters/ConvolutionCommand.h"
#include "ConvolutionFilterGUI.h"
#include "filters/MultiConvolutionCommand.h"
#include "MultiConvolutionFilterGUI.h"
#include "Editor/widgets/cards/CardEditors.h"
#include "filters/VSTPluginCommand.h"
#include "VSTPluginFilterGUI.h"
#include "filters/loudnessCorrection/LoudnessCorrectionCommand.h"
#include "LoudnessCorrectionFilterGUI.h"
#include "Editor/widgets/cards/SubwooferRoutingCardEditor.h"
#include "filters/subwooferRouting/SubwooferRoutingCommand.h"
#include "DitherFilterGUI.h"

namespace
{
IFilterGUI* readExpression(FilterTable&, QString& command, QString& parameters)
{
	// A row is dynamic only when the engine's lexer finds an expression
	// segment; escaped and unterminated backticks remain legacy-editable
	// (audit #467 TD-49).
	if (InlineExpression::containsExpression(parameters.toStdWString()))
		command = "";

	return nullptr;
}

IFilterGUI* readComment(FilterTable&, QString& command, QString&)
{
	if (command.startsWith(QLatin1Char('#')))
		command = command.mid(1).trimmed();
	return nullptr;
}

IFilterGUI* readInclude(FilterTable& table, QString& command, QString& parameters)
{
	IncludeFilterGUI* result = nullptr;

	// Parse through the shared codec so the GUI edits the path exactly as the
	// engine will load it (leading whitespace stripped, the rest verbatim).
	IncludeCommand cmd;
	if (IncludeCommand::parse(command.toStdWString(), parameters.toStdWString(), cmd))
	{
		result = new IncludeFilterGUI(&table, QString::fromStdWString(cmd.path));
	}

	return result;
}

IFilterGUI* readDevice(FilterTable& table, QString& command, QString& parameters)
{
	DeviceFilterGUI* result = nullptr;

	if (command == "Device")
	{
		result = new DeviceFilterGUI(table.getOutputDevices() + table.getInputDevices());
		result->load(parameters);
	}

	return result;
}

IFilterGUI* readChannel(FilterTable& table, QString& command, QString& parameters)
{
	ChannelFilterGUI* result = nullptr;

	if (command == "Channel")
	{
		result = new ChannelFilterGUI(parameters, table.getSelectedChannelMask());
	}

	return result;
}

IFilterGUI* readStage(FilterTable&, QString& command, QString& parameters)
{
	StageFilterGUI* result = nullptr;

	if (command == "Stage")
	{
		result = new StageFilterGUI(parameters);
	}

	return result;
}

IFilterGUI* readPreamp(FilterTable&, QString& command, QString& parameters)
{
	PreampFilterGUI* result = nullptr;

	if (command == "Preamp")
	{
		// Parse the config line through the engine's single owning parse routine
		// and populate the GUI directly from the resulting command, instead of
		// constructing a throwaway PreampFilter just to read its dB gain back.
		std::wstring commandWStr = command.toStdWString();
		std::wstring paramWStr = parameters.toStdWString();
		PreampCommand cmd;
		// A 0 dB line parses as valid (just noOp), so the Editor shows the preamp
		// GUI for it like the canonical card editor does; only a malformed
		// parameter (cmd.valid == false) yields no GUI. (Going through the
		// engine's filter creation instead would drop 0 dB - the engine skips
		// the no-op filter - leaving that line without a preamp editor.)
		if (PreampCommand::parse(commandWStr, paramWStr, cmd) && cmd.valid)
			result = new PreampFilterGUI(cmd.dbGain);
	}

	return result;
}

IFilterGUI* readBiQuad(FilterTable&, QString& command, QString& parameters)
{
	BiQuadFilterGUI* result = nullptr;

	if (command.startsWith("Filter"))
	{
		// Parse the config line through the engine's single owning parse routine
		// and populate the GUI directly from the resulting command, instead of
		// constructing a throwaway BiQuadFilter just to read its fields back.
		std::wstring commandWStr = command.toStdWString();
		std::wstring paramWStr = parameters.toStdWString();
		BiQuadCommand cmd;
		if (BiQuadCommand::parse(commandWStr, paramWStr, cmd))
			result = new BiQuadFilterGUI(cmd);
	}

	return result;
}

IFilterGUI* readDelay(FilterTable&, QString& command, QString& parameters)
{
	DelayFilterGUI* result = nullptr;

	if (command == "Delay")
	{
		// Parse through the shared codec rather than the engine factory: the
		// factory's no-op gate rejects a 0 delay (the insert template's own
		// "Delay: 0 ms"), but the GUI must still open for it.
		DelayCommand cmd;
		if (DelayCommand::parse(parameters.toStdWString(), cmd))
			result = new DelayFilterGUI(cmd.delay, cmd.isMs);
	}

	return result;
}

IFilterGUI* readCopy(FilterTable& table, QString& command, QString& parameters)
{
	CopyFilterGUI* result = nullptr;

	if (command == "Copy")
	{
		// Parse the routing with the same shared parser the engine factory uses,
		// straight into the Qt-free std::vector<Assignment>; no CopyFilter is
		// built to read it back.
		std::vector<Assignment> assignments = parseCopyAssignments(parameters.toStdWString());
		result = new CopyFilterGUI(assignments, &table);
	}

	return result;
}

IFilterGUI* readGraphicEQ(FilterTable& table, QString& command, QString& parameters)
{
	GraphicEQFilterGUI* result = nullptr;

	if (command == "GraphicEQ")
	{
		// Parse the node list with the same shared parser the engine factory uses,
		// straight into the Qt-free struct, instead of building a throwaway
		// GraphicEQFilter (with its IR/FFT setup) just to read its nodes back.
		GraphicEQCommand cmd;
		cmd.parse(parameters.toStdWString());
		result = new GraphicEQFilterGUI(cmd.nodes, table.legacyRowPath(), &table);
	}

	return result;
}

IFilterGUI* readConvolution(FilterTable& table, QString& command, QString& parameters)
{
	ConvolutionFilterGUI* result = nullptr;

	ConvolutionCommand cmd;
	if (ConvolutionCommand::parse(command.toStdWString(), parameters.toStdWString(), cmd))
	{
		result = new ConvolutionFilterGUI(table.legacyRowPath(), table.legacyConvolutionRate(), QString::fromStdWString(cmd.path));
	}

	return result;
}

IFilterGUI* readMultiConvolution(FilterTable& table, QString& command, QString& parameters)
{
	// Claim any "MultiConvolution" line by its keyword, even one that has no
	// channel and path yet. The Insert menu drops a bare "MultiConvolution:"
	// template with empty parameters; MultiConvolutionCommand::parse rejects that
	// (it needs both tokens), but ConvolutionCommand::parse is lenient enough to
	// accept a bare "Convolution:" for exactly this reason. This chain runs
	// when no card editor took the line (the legacy list, or a card creator
	// that returned nothing: FilterTable::createFilterGUI decides the card
	// first and builds no legacy GUI for a card-covered line), so returning
	// null here would leave such a row with no editor at all.
	if (command != QStringLiteral("MultiConvolution"))
		return nullptr;

	MultiConvolutionCommand cmd;
	MultiConvolutionCommand::parse(command.toStdWString(), parameters.toStdWString(), cmd);
	return new MultiConvolutionFilterGUI(table.legacyRowPath(),
		QString::fromStdWString(cmd.serializeMappingsOnly()), QString::fromStdWString(cmd.path));
}

IFilterGUI* readSpatial(FilterTable& table, QString& command, QString& parameters)
{
	// The frozen LegacyEditor path shows the Hilbert and Velvet card editors
	// too; the cards' creators build them, so both modes read
	// the device's sample rate and channels when the row is built.
	if (command == QStringLiteral("Hilbert") || command == QStringLiteral("Velvet"))
	{
		if (const auto create = CardEditors::find(command, parameters))
			return create(&table, command, parameters);
	}
	return nullptr;
}

IFilterGUI* readVSTPlugin(FilterTable&, QString& command, QString& parameters)
{
	VSTPluginFilterGUI* result = nullptr;

	if (command == "VSTPlugin")
	{
		// Parse straight into the shared command struct. This reuses the engine's
		// exact parameter grammar without building (and immediately destroying) a
		// real VSTPluginFilter, and never loads a plugin binary: getInstance only
		// returns the cached library object, the DLL is loaded later by the GUI.
		VSTPluginCommand cmd = VSTPluginCommand::parse(parameters.toStdWString());
		const std::optional<VST3BusContract> busContract = cmd.hasBusContract
			? std::optional<VST3BusContract>(cmd.busContract) : std::nullopt;
		result = new VSTPluginFilterGUI(makeVstCardBackend(VstCardBackend::Row::Legacy,
			cmd.libraryPath, cmd.libraryPath.empty() ? L"" : cmd.chunkData,
			cmd.libraryPath.empty() ? std::unordered_map<std::wstring, float>() : cmd.paramMap),
			cmd.stereoInput, busContract, cmd.inputChannels, cmd.outputChannels);
	}

	return result;
}

IFilterGUI* readLoudnessCorrection(FilterTable& table, QString& command, QString& parameters)
{
	LoudnessCorrectionFilterGUI* result = nullptr;

	// Parse through the shared codec so the GUI accepts exactly what the
	// engine accepts.
	LoudnessCorrectionCommand cmd;
	if (LoudnessCorrectionCommand::parse(command.toStdWString(), parameters.toStdWString(), cmd))
	{
		result = new LoudnessCorrectionFilterGUI(cmd.referenceLevel, cmd.referenceOffset, cmd.attenuation);
#ifdef Q_OS_WIN
		table.watchVolume();
#endif
	}

	return result;
}

IFilterGUI* readSubwooferRouting(FilterTable& table, QString& command, QString& parameters)
{
	if (command != QStringLiteral("SubwooferRouting"))
		return nullptr;

	SubwooferRoutingCommand parsed;
	QString parseError;
	if (parameters.trimmed().isEmpty())
	{
		parsed.form = SubwooferRoutingCommand::Form::State;
	}
	else
	{
		std::wstring error;
		if (!SubwooferRoutingCommand::parse(command.toStdWString(),
			parameters.toStdWString(), parsed, &error))
		{
			parseError = QString::fromStdWString(error);
		}
	}

	// Read when the row is built, not at initialize: the device can change
	// after the table is set up. This frozen path keeps its 48 kHz stand-in
	// for an unknown rate; the card path passes 0 (no device checks).
	const unsigned rate = table.deviceSampleRate();
	return new SubwooferRoutingCardEditor(&table, parsed, table.legacyRowPath(),
		rate == 0 ? 48000 : rate, parameters, parseError);
}

IFilterGUI* readDither(FilterTable&, QString& command, QString& parameters)
{
	// Every Dither line gets the row, a refused one included, as every one
	// gets the card: the row shows the engine's message instead of leaving
	// the line as raw text.
	if (command == QLatin1String("Dither"))
		return new DitherFilterGUI(parameters);
	return nullptr;
}

using Reader = IFilterGUI* (*)(FilterTable&, QString&, QString&);

// Expressions and comments rewrite the command before the other readers see it.
constexpr Reader readers[] = {
	readExpression,
	readComment,
	readInclude,
	readDevice,
	readChannel,
	readStage,
	readPreamp,
	readBiQuad,
	readDelay,
	readCopy,
	readGraphicEQ,
	readConvolution,
	readMultiConvolution,
	readSpatial,
	readVSTPlugin,
	readLoudnessCorrection,
	readSubwooferRouting,
	readDither,
};
}

IFilterGUI* LegacyRows::create(FilterTable& table, const QString& line, bool decorate)
{
	const auto pos = line.indexOf(':');
	QString command = pos == -1 ? QString() : line.left(pos).trimmed();
	QString parameters = pos == -1 ? QString() : line.mid(pos + 1);
	const bool commented = command.startsWith(QLatin1Char('#'));
	for (Reader read : readers)
	{
		if (IFilterGUI* gui = read(table, command, parameters))
			return decorate ? new CommentFilterGUI(gui, commented) : gui;
		if (command.isEmpty())
			break;
	}
	return nullptr;
}
