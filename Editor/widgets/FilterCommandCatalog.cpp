/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "FilterCommandCatalog.h"

#include <QCoreApplication>

#include "Editor/widgets/FilterCardKind.h"

namespace FilterCommandCatalog
{
namespace
{
constexpr const char* cardContext = "FilterCardModel";
constexpr const char* pickerContext = "FilterPickerView";
}

const QList<CommandEntry>& commands()
{
	static const QList<CommandEntry> entries = {
		{ "#", "comment", "#", "#94a3b8", "comment-bubble", false, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Comment"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "A note EqualizerAPO skips while processing"),
		  "# Living room preset - tuned by ear" },
		{ "Preamp", "preamp", "PRE", "#f59e0b", "preamp-gain", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Preamp"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Applies overall gain before the other filters"),
		  "Preamp: -6 dB" },
		// Dither changes no routing and is not a channel-selection target: the
		// engine applies it on every output channel, after every other filter,
		// wherever the line stands. The neutral is Include's (no new colours).
		{ "Dither", "dither", "DTH", "#64748b", "dither-steps", false, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Dither"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Reduces the output to the device's PCM depth with dither, after every other filter") },
		{ "Delay", "delay", "DLY", "#14b8a6", "delay-clock", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Delay"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Delays the signal by a time or distance") },
		{ "Hilbert", "hilbert", "H90", "#6366f1", "eq-allpass", false, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Hilbert transform"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Shifts phase by 90 degrees per channel, as in crossfeed synthesis"),
		  "Hilbert: Shift=SL,SR Align=L,R Direction=-90" },
		{ "Velvet", "velvet", "VEL", "#d946ef", "effect-velvet", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Velvet decorrelator"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Decorrelates channels with sparse velvet noise for a wider image"),
		  "Velvet: Mode=Dynamic Amount=85% Length=27.5625ms Density=1088.435/s Evolution=5s Transition=250ms Decay=-60dB Variation=2050083136" },
		// The five tone and stereo effects of issue #674, one command each. They
		// share Include's neutral (no new colours).
		{ "Contour", "contour", "CTR", "#64748b", "effect-contour", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Contour"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Lowers the mids and lifts the highs") },
		{ "BassShape", "bassshape", "BASS", "#64748b", "effect-bass", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Bass shape"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Boosts the low end, deep or punchy") },
		{ "TrebleLift", "treblelift", "TRBL", "#64748b", "effect-treble", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Treble lift"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Lifts the highs above a chosen frequency") },
		{ "Harmonics", "harmonics", "HARM", "#64748b", "effect-harmonics", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Harmonics"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Adds even harmonics to the sound") },
		{ "StereoWidth", "stereowidth", "WIDE", "#64748b", "effect-width", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Stereo width"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Widens or narrows the stereo image") },
		{ "Compressor", "compressor", "COMP", "#64748b", "effect-compressor", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Compressor"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Turns loud passages down") },
		{ "Limiter", "limiter", "LIM", "#64748b", "effect-limiter", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Limiter"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Keeps peaks from going over a level you set") },
		{ "Filter", "biquad", "BQUAD", "#22c55e", "eq-peaking", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Biquad"),
		  nullptr,
		  "Filter 1: ON PK Fc 1000 Hz Gain 6 dB Q 0.71" },
		{ "GraphicEQ", "graphiceq", "GEQ", "#8b5cf6", "graphic-eq", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Graphic EQ"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Sets a gain for each graphic-EQ band"),
		  "GraphicEQ: 25 -4.5; 100 -2; 1000 0; 8000 3.5; 16000 1" },
		{ "Copy", "copy", "CPY", "#06b6d4", "route-channels", true, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Copy"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Mixes and routes the signal between channels"),
		  "Copy: VC=0.5*L+0.5*R R=L" },
		{ "Channel", "channel", "CH", "#3b82f6", "channel-select", true, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Channel"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Selects which channels the following filters affect"),
		  "Channel: L R" },
		{ "NewChannel", "newchannel", "VCH", "#06b6d4", "channel-add", true, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "New channel"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Creates silent virtual channels and adds them to the selection"),
		  "NewChannel: VC VRL VRR" },
		{ "Send", "send", "SEND", "#06b6d4", "send-endpoint", true, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Send"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Hands channels to the equalizer of another playback endpoint"),
		  // The endpoint the gallery's synthetic devices receive on.
		  "Send: {0d6a0000-0000-4000-8000-000000000002} L=L+0.5*R R=R Latency=20" },
		{ "Include", "include", "INC", "#64748b", "file-include", true, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Include"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Loads another configuration file here") },
		{ "Convolution", "convolution", "CONV", "#ec4899", "waveform", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Convolution"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Applies an impulse response, such as a room or reverb") },
		{ "MultiConvolution", "convolution", "MCONV", "#ec4899", "multi-convolution", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "MultiConvolution"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Convolves each channel's own signal with several IR channels") },
		{ "VSTPlugin", "vst", "VST", "#a855f7", "plugin", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "VST Plugin"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Runs a VST audio plugin, with explicit VST3 input and output bus layouts") },
		{ "Device", "device", "DEV", "#64748b", "device-speaker", false, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Device"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Limits the following filters to one device") },
		{ "Stage", "stage", "STG", "#f97316", "stage-chain", false, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Stage"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Chooses the processing stage for the following filters"),
		  "Stage: pre-mix post-mix" },
		{ "LoudnessCorrection", "loudness", "LOUD", "#eab308", "loudness", false, true,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Loudness"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Compensates hearing at low listening levels") },
		{ "SubwooferRouting", "subwooferrouting", "SUB", "#84cc16", "subwoofer-routing", false, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Subwoofer routing"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Applies crossover filtering and routes bass and source LFE per speaker group") },
		// SpatialObjects adds its layout's channels, as NewChannel adds its own,
		// and is speaker management like SubwooferRouting, whose colour it shares.
		{ "SpatialObjects", "spatialobjects", "OBJ", "#84cc16", "spatial-objects", true, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Spatial objects"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Renders the spatial sound of games and apps to your own speaker layout") },
		{ "If", "if", "IF", "#f43f5e", "logic-if", false, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "If"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Applies the following filters only when a condition holds"),
		  "If: inputChannelCount == 2" },
		{ "ElseIf", "if", "ELIF", "#f43f5e", "logic-if", false, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Else if"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Tries another condition when the previous one failed"),
		  "ElseIf: inputChannelCount == 6" },
		{ "Else", "if", "ELSE", "#f43f5e", "logic-if", false, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Else"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Runs when none of the conditions above matched") },
		{ "EndIf", "if", "ENDIF", "#f43f5e", "logic-if", false, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "End if"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Closes the conditional block") },
		{ "Eval", "eval", "EVAL", "#0ea5e9", "logic-eval", false, false,
		  QT_TRANSLATE_NOOP("FilterCardModel", "Eval"),
		  QT_TRANSLATE_NOOP("FilterPickerView", "Computes a variable from an expression"),
		  "Eval: bass = 3" }
	};
	return entries;
}

const CommandEntry* entryForKeyword(const QString& canonicalKeyword)
{
	for (const CommandEntry& entry : commands())
		if (canonicalKeyword == QLatin1String(entry.keyword))
			return &entry;
	return nullptr;
}

const CommandEntry* entryForCommandWord(const QString& word)
{
	const QString normalized = word.trimmed();
	if (normalized.compare(QLatin1String("comment"), Qt::CaseInsensitive) == 0)
		return entryForKeyword(QStringLiteral("#"));
	for (const CommandEntry& entry : commands())
		if (normalized.compare(QLatin1String(entry.keyword), Qt::CaseInsensitive) == 0)
			return &entry;
	return nullptr;
}

bool channelSelectionGatesType(const QString& type)
{
	for (const CommandEntry& entry : commands())
		if (entry.channelSelectionTarget && type == QLatin1String(entry.type))
			return true;
	return false;
}

QString badgeIconResource(const QString& type, const QString& badge)
{
	// Prefix matching folds the command's long vocabulary onto the eight
	// response-curve glyphs (LPQ rides with LP, LSC with LS, PEQ/MODAL with
	// PK); an unparsed biquad ("BQUAD", "IIR") falls through to the Filter
	// entry's generic peaking curve below, mirroring the picker's fallback.
	if (filterCardKindFromType(type) == FilterCardKind::Biquad)
		for (const BiquadCurveEntry& curve : biquadCurves())
			if (badge.startsWith(QLatin1String(curve.code)))
				return iconResource(curve.icon);

	const CommandEntry* firstOfType = nullptr;
	for (const CommandEntry& entry : commands())
	{
		if (type != QLatin1String(entry.type))
			continue;
		if (badge == QLatin1String(entry.badge))
			return iconResource(entry.icon);
		if (firstOfType == nullptr)
			firstOfType = &entry;
	}
	return firstOfType == nullptr ? QString() : iconResource(firstOfType->icon);
}

const QList<BiquadCurveEntry>& biquadCurves()
{
	// Order matters twice: badge matching walks the list with startsWith, and
	// the Filter-line token scan keeps the historical first-match order.
	static const QList<BiquadCurveEntry> entries = {
		{ "PK", "eq-peaking",
		  QT_TRANSLATE_NOOP("FilterPickerView", "Boosts or cuts a band around a center frequency") },
		{ "LP", "eq-lowpass",
		  QT_TRANSLATE_NOOP("FilterPickerView", "Passes the lows and rolls off above the cutoff") },
		{ "HP", "eq-highpass",
		  QT_TRANSLATE_NOOP("FilterPickerView", "Passes the highs and rolls off below the cutoff") },
		{ "BP", "eq-bandpass",
		  QT_TRANSLATE_NOOP("FilterPickerView", "Passes a band around the center and drops the rest") },
		{ "LS", "eq-lowshelf",
		  QT_TRANSLATE_NOOP("FilterPickerView", "Raises or lowers everything below the corner frequency") },
		{ "HS", "eq-highshelf",
		  QT_TRANSLATE_NOOP("FilterPickerView", "Raises or lowers everything above the corner frequency") },
		{ "NO", "eq-notch",
		  QT_TRANSLATE_NOOP("FilterPickerView", "Cuts a narrow band deeply and leaves the rest") },
		{ "AP", "eq-allpass",
		  QT_TRANSLATE_NOOP("FilterPickerView", "Changes phase and group delay around the center frequency. Level remains unchanged.") }
	};
	return entries;
}

const QList<TemplateEntry>& pickerTemplates()
{
	static const QList<TemplateEntry> entries = {
		// General: the two lines that process nothing themselves. Include stands
		// here rather than in Control so that it is reached without scrolling
		// past every filter.
		{ QT_TRANSLATE_NOOP("CommentFilterTemplate", "Comment"), "CommentFilterTemplate",
		  "# ", TemplateKind::Literal, nullptr, nullptr },
		{ QT_TRANSLATE_NOOP("IncludeFilterTemplate", "Include (Include configuration file)"), "IncludeFilterTemplate",
		  "Include:", TemplateKind::Literal, nullptr, nullptr },
		// Basic filters
		{ QT_TRANSLATE_NOOP("PreampFilterTemplate", "Preamp (Preamplification)"), "PreampFilterTemplate",
		  "Preamp: 0 dB", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("PreampFilterTemplate", "Basic filters"), "PreampFilterTemplate" },
		{ QT_TRANSLATE_NOOP("FilterCommandCatalog", "Dither (Dither to the device's PCM depth)"), "FilterCommandCatalog",
		  "Dither: TPDF auto", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("PreampFilterTemplate", "Basic filters"), "PreampFilterTemplate" },
		{ QT_TRANSLATE_NOOP("CopyFilterTemplate", "Copy (Copy between channels)"), "CopyFilterTemplate",
		  "Copy: ", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("CopyFilterTemplate", "Basic filters"), "CopyFilterTemplate" },
		// An empty "NewChannel:" is a parse error, so the template names one.
		{ QT_TRANSLATE_NOOP("FilterCommandCatalog", "NewChannel (Create virtual channels)"), "FilterCommandCatalog",
		  "NewChannel: VC", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("CopyFilterTemplate", "Basic filters"), "CopyFilterTemplate" },
		// Parametric filters
		{ QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Peaking filter"), "BiQuadFilterTemplate",
		  "Filter: ON PK Fc 100 Hz Gain 0 dB Q 10", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Parametric filters"), "BiQuadFilterTemplate" },
		{ QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Low-pass filter"), "BiQuadFilterTemplate",
		  "Filter: ON LP Fc 100 Hz", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Parametric filters"), "BiQuadFilterTemplate" },
		{ QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "High-pass filter"), "BiQuadFilterTemplate",
		  "Filter: ON HP Fc 100 Hz", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Parametric filters"), "BiQuadFilterTemplate" },
		{ QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Band-pass filter"), "BiQuadFilterTemplate",
		  "Filter: ON BP Fc 100 Hz Q 10", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Parametric filters"), "BiQuadFilterTemplate" },
		{ QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Low-shelf filter"), "BiQuadFilterTemplate",
		  "Filter: ON LS Fc 100 Hz Gain 0 dB", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Parametric filters"), "BiQuadFilterTemplate" },
		{ QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "High-shelf filter"), "BiQuadFilterTemplate",
		  "Filter: ON HS Fc 100 Hz Gain 0 dB", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Parametric filters"), "BiQuadFilterTemplate" },
		{ QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Notch filter"), "BiQuadFilterTemplate",
		  "Filter: ON NO Fc 100 Hz", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Parametric filters"), "BiQuadFilterTemplate" },
		{ QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "1st-order all-pass"), "BiQuadFilterTemplate",
		  "Filter: ON AP Fc 100 Hz Order 1", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Phase & Time"), "BiQuadFilterTemplate" },
		{ QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "2nd-order all-pass"), "BiQuadFilterTemplate",
		  "Filter: ON AP Fc 100 Hz Q 0.707 Order 2", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("BiQuadFilterTemplate", "Phase & Time"), "BiQuadFilterTemplate" },
		{ QT_TRANSLATE_NOOP("DelayFilterTemplate", "Delay"), "DelayFilterTemplate",
		  "Delay: 0 ms", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("DelayFilterTemplate", "Phase & Time"), "DelayFilterTemplate" },
		{ QT_TRANSLATE_NOOP("SpatialFilterTemplate", "Hilbert transform"), "SpatialFilterTemplate",
		  "Hilbert: Shift=ALL Direction=-90", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("SpatialFilterTemplate", "Phase & Time"), "SpatialFilterTemplate" },
		// Graphic equalizers
		{ QT_TRANSLATE_NOOP("GraphicEQFilterTemplate", "15-band graphic equalizer"), "GraphicEQFilterTemplate",
		  nullptr, TemplateKind::GraphicEQBands15,
		  QT_TRANSLATE_NOOP("GraphicEQFilterTemplate", "Graphic equalizers"), "GraphicEQFilterTemplate" },
		{ QT_TRANSLATE_NOOP("GraphicEQFilterTemplate", "31-band graphic equalizer"), "GraphicEQFilterTemplate",
		  nullptr, TemplateKind::GraphicEQBands31,
		  QT_TRANSLATE_NOOP("GraphicEQFilterTemplate", "Graphic equalizers"), "GraphicEQFilterTemplate" },
		{ QT_TRANSLATE_NOOP("GraphicEQFilterTemplate", "Graphic equalizer with variable bands"), "GraphicEQFilterTemplate",
		  "GraphicEQ: ", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("GraphicEQFilterTemplate", "Graphic equalizers"), "GraphicEQFilterTemplate" },
		// Advanced filters
		{ QT_TRANSLATE_NOOP("ConvolutionFilterTemplate", "Convolution (Convolution with impulse response)"), "ConvolutionFilterTemplate",
		  "Convolution:", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("ConvolutionFilterTemplate", "Advanced filters"), "ConvolutionFilterTemplate" },
		{ QT_TRANSLATE_NOOP("MultiConvolutionFilterTemplate", "MultiConvolution (BRIR / multi-input synthesis convolution)"), "MultiConvolutionFilterTemplate",
		  "MultiConvolution:", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("MultiConvolutionFilterTemplate", "Advanced filters"), "MultiConvolutionFilterTemplate" },
		{ QT_TRANSLATE_NOOP("LoudnessCorrectionFilterTemplate", "Loudness correction"), "LoudnessCorrectionFilterTemplate",
		  "LoudnessCorrection: State 1 ReferenceLevel 0 ReferenceOffset 0 Attenuation 1.0", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("LoudnessCorrectionFilterTemplate", "Advanced filters"), "LoudnessCorrectionFilterTemplate" },
		// Effects. Every row has the catalogue's own section context: the
		// pickers group by the translated text, so one section must be one
		// string.
		{ QT_TRANSLATE_NOOP("FilterCommandCatalog", "Contour"), "FilterCommandCatalog",
		  "Contour: Amount=50% Frequency=3500Hz", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("FilterCommandCatalog", "Effects"), "FilterCommandCatalog" },
		{ QT_TRANSLATE_NOOP("FilterCommandCatalog", "Bass shape"), "FilterCommandCatalog",
		  "BassShape: Mode=Deep Amount=30%", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("FilterCommandCatalog", "Effects"), "FilterCommandCatalog" },
		{ QT_TRANSLATE_NOOP("FilterCommandCatalog", "Treble lift"), "FilterCommandCatalog",
		  "TrebleLift: Amount=30% Frequency=8000Hz", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("FilterCommandCatalog", "Effects"), "FilterCommandCatalog" },
		{ QT_TRANSLATE_NOOP("FilterCommandCatalog", "Harmonics"), "FilterCommandCatalog",
		  "Harmonics: Amount=30% Drive=0dB From=3000Hz", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("FilterCommandCatalog", "Effects"), "FilterCommandCatalog" },
		{ QT_TRANSLATE_NOOP("FilterCommandCatalog", "Stereo width"), "FilterCommandCatalog",
		  "StereoWidth: Width=130% Above=0Hz", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("FilterCommandCatalog", "Effects"), "FilterCommandCatalog" },
		{ QT_TRANSLATE_NOOP("FilterCommandCatalog", "Compressor"), "FilterCommandCatalog",
		  "Compressor: Threshold -16 dB Ratio 3 Attack 3 ms Release 120 ms", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("FilterCommandCatalog", "Effects"), "FilterCommandCatalog" },
		{ QT_TRANSLATE_NOOP("FilterCommandCatalog", "Limiter"), "FilterCommandCatalog",
		  "Limiter: Ceiling -3 dB Release 70 ms", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("FilterCommandCatalog", "Effects"), "FilterCommandCatalog" },
		{ QT_TRANSLATE_NOOP("SpatialFilterTemplate", "Velvet decorrelator"), "SpatialFilterTemplate",
		  "Velvet: Mode=Dynamic Amount=100% Length=27.5625ms Density=1088.435/s Evolution=5s Transition=250ms Decay=-60dB Variation=2050083136",
		  TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("FilterCommandCatalog", "Effects"), "FilterCommandCatalog" },
		// Plugins
		{ QT_TRANSLATE_NOOP("VSTPluginFilterTemplate", "VST plugin"), "VSTPluginFilterTemplate",
		  "VSTPlugin:", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("VSTPluginFilterTemplate", "Plugins"), "VSTPluginFilterTemplate" },
		// Speaker management
		{ QT_TRANSLATE_NOOP("SubwooferRoutingFilterTemplate", "Subwoofer routing (crossover + LFE routing)"), "SubwooferRoutingFilterTemplate",
		  nullptr, TemplateKind::SubwooferRoutingDefaultState,
		  QT_TRANSLATE_NOOP("SubwooferRoutingFilterTemplate", "Speaker management"), "SubwooferRoutingFilterTemplate" },
		{ QT_TRANSLATE_NOOP("FilterCommandCatalog", "Spatial objects (spatial sound on your speaker layout)"), "FilterCommandCatalog",
		  "SpatialObjects: Layout 7.1.4", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("SubwooferRoutingFilterTemplate", "Speaker management"), "SubwooferRoutingFilterTemplate" },
		{ QT_TRANSLATE_NOOP("ExpressionFilterTemplate", "Eval (Evaluate expression)"), "ExpressionFilterTemplate",
		  "Eval: ", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("ExpressionFilterTemplate", "Control"), "ExpressionFilterTemplate" },
		{ QT_TRANSLATE_NOOP("DeviceFilterTemplate", "Device (Select device)"), "DeviceFilterTemplate",
		  "Device: all", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("DeviceFilterTemplate", "Control"), "DeviceFilterTemplate" },
		{ QT_TRANSLATE_NOOP("ChannelFilterTemplate", "Channel (Select channels)"), "ChannelFilterTemplate",
		  "Channel: all", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("ChannelFilterTemplate", "Control"), "ChannelFilterTemplate" },
		{ QT_TRANSLATE_NOOP("FilterCommandCatalog", "Send (Send channels to another endpoint)"), "FilterCommandCatalog",
		  "Send:", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("ChannelFilterTemplate", "Control"), "ChannelFilterTemplate" },
		{ QT_TRANSLATE_NOOP("StageFilterTemplate", "Stage (Select processing stage)"), "StageFilterTemplate",
		  "Stage: post-mix", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("StageFilterTemplate", "Control"), "StageFilterTemplate" },
		{ QT_TRANSLATE_NOOP("ExpressionFilterTemplate", "If (Begin conditional section)"), "ExpressionFilterTemplate",
		  "If: ", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("ExpressionFilterTemplate", "Branching"), "ExpressionFilterTemplate" },
		{ QT_TRANSLATE_NOOP("ExpressionFilterTemplate", "ElseIf (Alternative condition)"), "ExpressionFilterTemplate",
		  "ElseIf: ", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("ExpressionFilterTemplate", "Branching"), "ExpressionFilterTemplate" },
		{ QT_TRANSLATE_NOOP("ExpressionFilterTemplate", "Else (Fallback section)"), "ExpressionFilterTemplate",
		  "Else:", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("ExpressionFilterTemplate", "Branching"), "ExpressionFilterTemplate" },
		{ QT_TRANSLATE_NOOP("ExpressionFilterTemplate", "EndIf (End conditional section)"), "ExpressionFilterTemplate",
		  "EndIf:", TemplateKind::Literal,
		  QT_TRANSLATE_NOOP("ExpressionFilterTemplate", "Branching"), "ExpressionFilterTemplate" }
	};
	return entries;
}

QString insertedLine(const QString& keyword)
{
	const QString start = keyword == QLatin1String("#") ? keyword : keyword + QLatin1Char(':');
	for (const TemplateEntry& entry : pickerTemplates())
		if (entry.kind == TemplateKind::Literal && QLatin1String(entry.line).startsWith(start))
			return QLatin1String(entry.line);
	return QString();
}

QString sceneLine(const QString& keyword)
{
	const CommandEntry* entry = entryForKeyword(keyword);
	if (entry == nullptr)
		return QString();
	return entry->sceneLine != nullptr ? QString(QLatin1String(entry->sceneLine)) : insertedLine(keyword);
}

QString iconResource(const char* baseName)
{
	if (baseName == nullptr)
		return QString();
	return QStringLiteral(":/icons/modern/%1.svg").arg(QLatin1String(baseName));
}

QString title(const CommandEntry& entry)
{
	return QCoreApplication::translate(cardContext, entry.title);
}

QString description(const CommandEntry& entry)
{
	if (entry.description == nullptr)
		return QString();
	return QCoreApplication::translate(pickerContext, entry.description);
}

QString curveDescription(const BiquadCurveEntry& entry)
{
	return QCoreApplication::translate(pickerContext, entry.description);
}

QString firstOrderAllPassDescription()
{
	return QCoreApplication::translate(pickerContext,
		"First order. Rotates 180 degrees in total, passing 90 degrees at Fc.");
}

QString templateName(const TemplateEntry& entry)
{
	return QCoreApplication::translate(entry.nameContext, entry.name);
}

QStringList templatePath(const TemplateEntry& entry)
{
	if (entry.section == nullptr)
		return QStringList();
	return QStringList(QCoreApplication::translate(entry.sectionContext, entry.section));
}
}
