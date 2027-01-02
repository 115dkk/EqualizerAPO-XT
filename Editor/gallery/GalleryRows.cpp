/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/gallery/GalleryRows.h"

#include <QFileInfo>

#include "Editor/widgets/FilterCommandCatalog.h"
#include "SubwooferRouting/Preset.h"
#include "SubwooferRouting/StateCodec.h"

namespace SkinGalleryDetail
{
// Representative rows: a parametric filter, a shelf filter (three knobs in
// the legacy BiQuad GUI hosted by the card body), a peaking filter at 0 dB
// (the bipolar gain knob at its neutral detent), the preamp card (the
// bare knob + value scrub pair - the row that shows whether a skin seats
// custom widgets directly on its surface), the reference-card rows and an
// empty Copy row (the routing editor's empty state).
//
// The reference rows (Include / Convolution / MultiConvolution / VST) render
// against synthetic target files written next to a synthetic config file
// (buildReferenceFiles), so the resolved cards show their healthy named-entity
// state with a deterministic impulse-response readout. include_missing keeps
// the broken-reference transition (MISSING + Locate) in every
// skin's judged set. The VST library is intentionally unresolvable; the card
// renders its missing/not-loaded state, which doubles as the recovery-entry
// showcase. The two MultiConvolution rows cover the mapping-form card (the
// per-skin routing view over a 4-channel BRIR, both ears mapped) and the
// freshly inserted empty state; the empty one also guards the Insert path,
// where a bare "MultiConvolution:" template must still resolve to the card
// body and not fall back to an empty row. The comment and stage rows judge
// the in-place note editor and the two-lane stage card. The two device rows
// split the card's grammar over the synthetic endpoints (galleryDevices):
// "device" shows an engaged playback switch and an engaged capture well next
// to an idle endpoint (the routed/at-rest contrast every skin styles), while
// "device_all" shows the all-devices master engaged over powered-down
// endpoint chips.
// The inline-State fixture is generated through the core instead of pasting
// JSON, so the gallery always renders exactly what the codec would emit. The
// linked-profile fixture file (buildReferenceFiles) holds the same bytes.
QByteArray subwooferRoutingPresetJson()
{
	const subroute::PresetCreateResult preset =
		subroute::createBuiltInPreset(subroute::kIssue246FrontRear41PresetId);
	if (!preset.succeeded())
		return QByteArray();
	const subroute::StateEncodeResult encoded =
		subroute::encodeStateCanonical(*preset.state);
	if (!encoded.succeeded())
		return QByteArray();
	return QByteArray(encoded.text->data(),
		static_cast<int>(encoded.text->size()));
}

namespace
{
QString subwooferRoutingPresetRowLine()
{
	const QByteArray json = subwooferRoutingPresetJson();
	if (json.isEmpty())
		return QStringLiteral("SubwooferRouting:");
	return QStringLiteral("SubwooferRouting: State ") + QString::fromUtf8(json);
}

// Deterministic VST bus scenes exist only when the environment supplies real
// test plugins - the negotiation verdict can only be shown against a loaded
// ABI, never invented. CI builds TestVst3Plugin/TestVst2Plugin and points
// these variables at them; the VST3 fixture doubles as an upmixer when a
// copy carries the magic Upmixer.vst3 name (TestVst3Plugin's filename modes).
void appendVstBusRows(QList<GalleryRow>& rows)
{
	const QString quotedLibrary = QStringLiteral("VSTPlugin: Library \"%1\"");
	const QString vst3 = qEnvironmentVariable("EAPO_GALLERY_VST3_PLUGIN");
	if (!vst3.isEmpty() && QFileInfo::exists(vst3))
	{
		// The plain component accepts exactly stereo in / stereo out: an
		// explicit accepted contract (lamp-only verdict), the bare Auto
		// negotiation (pair verdict), and an honestly rejected 7.1 ask.
		rows.append({QStringLiteral("vst3_bus_accepted"),
			quotedLibrary.arg(vst3) + QStringLiteral(" Input Stereo Output Stereo")});
		rows.append({QStringLiteral("vst3_bus_auto"), quotedLibrary.arg(vst3)});
		rows.append({QStringLiteral("vst3_bus_rejected"),
			quotedLibrary.arg(vst3) + QStringLiteral(" Input Stereo Output 7.1")});
	}
	const QString upmixer = qEnvironmentVariable("EAPO_GALLERY_VST3_UPMIXER");
	if (!upmixer.isEmpty() && QFileInfo::exists(upmixer))
		rows.append({QStringLiteral("vst3_bus_upmix"),
			quotedLibrary.arg(upmixer) + QStringLiteral(" Input Stereo Output 7.1")});
	const QString vst2 = qEnvironmentVariable("EAPO_GALLERY_VST2_PLUGIN");
	if (!vst2.isEmpty() && QFileInfo::exists(vst2))
		rows.append({QStringLiteral("vst2_bus_ignored"),
			quotedLibrary.arg(vst2) + QStringLiteral(" Input Stereo Output 7.1")});
}

// A command shown with its line in the catalogue.
GalleryRow commandRow(const char* name, const char* keyword)
{
	const QString command = QLatin1String(keyword);
	return { QLatin1String(name), FilterCommandCatalog::sceneLine(command), command };
}
}

QList<GalleryRow> listedGalleryRows()
{
	QList<GalleryRow> rows = {
		commandRow("filter", "Filter"),
		{ QStringLiteral("shelf"), QStringLiteral("Filter 2: ON HSC Fc 8000 Hz Gain -2.5 dB Q 0.71") },
		{ QStringLiteral("gain0db"), QStringLiteral("Filter 3: ON PK Fc 1000 Hz Gain 0 dB Q 1") },
		commandRow("preamp", "Preamp"),
		{ QStringLiteral("include"), QStringLiteral("Include: example.txt"), QStringLiteral("Include") },
		{ QStringLiteral("include_nested"), QStringLiteral("Include: Surround\\example.txt") },
		{ QStringLiteral("include_missing"), QStringLiteral("Include: missing.txt") },
		{ QStringLiteral("vst"), QStringLiteral("VSTPlugin: Library example.dll"), QStringLiteral("VSTPlugin") },
		// The channel-fill rails on a forced contract: input rail under the
		// header, output rail under the body, expanded because both lists
		// are explicit. Deviceless, so the values render without a missing
		// verdict (no selection context to judge against).
		{ QStringLiteral("vst_slotfill"), QStringLiteral(
			  "VSTPlugin: Library example.vst3 Input 5.1 InputChannels L,R,C,-,SL,SR"
			  " Output 5.1 OutputChannels L,R,C,LFE,RL,RR") },
		{ QStringLiteral("device"), QStringLiteral("Device: Speakers Example Audio; Microphone Example Audio") },
		commandRow("device_all", "Device"),
		commandRow("channel", "Channel"),
		commandRow("comment", "#"),
		commandRow("stage", "Stage"),
		{ QStringLiteral("copy_empty"), FilterCommandCatalog::insertedLine(QStringLiteral("Copy")) },
		commandRow("copy", "Copy"),
		{ QStringLiteral("convolution"), QStringLiteral("Convolution: example.wav"), QStringLiteral("Convolution") },
		{ QStringLiteral("multiconvolution"), QStringLiteral("MultiConvolution: L=0+1 R=2+3 brir.wav"), QStringLiteral("MultiConvolution") },
		{ QStringLiteral("multiconvolution_empty"), FilterCommandCatalog::insertedLine(QStringLiteral("MultiConvolution")) },
		// The clean-install first impression: the graphic EQ card is the first
		// thing a fresh install shows, and the two raw-text shapes (a bare
		// note line and a programmatic If command) are the rows that once
		// rendered as nothing at all.
		commandRow("graphiceq", "GraphicEQ"),
		{ QStringLiteral("text"), QStringLiteral("plain note line without a command") },
		commandRow("iftext", "If"),
		// The custom-coefficient escape hatch: the IIR card states the order
		// and both coefficient rows (a 2nd-order Butterworth low-pass at fs/4,
		// a0 = 1). Appended last so the row numbers of every earlier scene
		// stay stable against the shot baseline.
		{ QStringLiteral("iir"), QStringLiteral("Filter: ON IIR Order 2 Coefficients 0.2929 0.5858 0.2929 1.0 -0.0 0.1716") },
		// A dynamic line (inline `expression` gain): the Preamp card opens in
		// dynamic mode - powered-down knob, the expression as a token in the
		// value position - instead of parsing the text as 0.0 and destroying
		// the expression on the first knob turn. Appended last (mid-list
		// insertion renumbers every following scene).
		{ QStringLiteral("dynpreamp"), QStringLiteral("Preamp: `bass + 3` dB") },
		// The all-pass card. It has no gain and its magnitude is flat, so the
		// card has to say in words what the filter does; these shots are how
		// that reads in each skin. Written as a bandwidth on purpose - the
		// spelling the editors used to lose - and appended last, because
		// inserting mid-list renumbers every following scene against the
		// stored baseline.
		{ QStringLiteral("allpass"), QStringLiteral("Filter 4: ON AP Fc 900 Hz BW Oct 1") },
		// A notch: the other gain-less biquad. The legacy row hides the gain
		// block for every type that has no gain and lets the remaining blocks
		// stretch into the space, so this row and the all-pass above it look
		// the same - which is the evidence that the all-pass row's spacing is
		// the .ui's own behaviour and not something this campaign introduced.
		{ QStringLiteral("notch"), QStringLiteral("Filter 5: ON NO Fc 800 Hz") },
		// Independent built-in phase and sparse-FIR cards. Velvet appears in
		// both time modes, plus a malformed line so the in-card repair state is
		// judged rather than dropping to raw text.
		commandRow("hilbert", "Hilbert"),
		commandRow("velvet_dynamic", "Velvet"),
		{ QStringLiteral("velvet_static"), QStringLiteral("Velvet: Mode=Static Amount=100% Length=27.5625ms Density=1088.435/s Evolution=5s Transition=250ms Decay=-60dB Variation=2050083136") },
		{ QStringLiteral("velvet_invalid"), QStringLiteral("Velvet: Mode=Dynamic Length=not-a-time") },
		// The Subwoofer Routing card in its two load-bearing shapes: the built-in
		// #246 preset as an inline State (built through the core so the JSON is
		// always the canonical bytes the engine sees), and a linked profile
		// whose file is missing, which is the warning state every skin must
		// carry without dropping the card. Appended last (mid-list insertion
		// renumbers every following scene against the stored baseline).
		{ QStringLiteral("subwooferrouting"), subwooferRoutingPresetRowLine(), QStringLiteral("SubwooferRouting") },
		{ QStringLiteral("subwooferrouting_missing"), QStringLiteral("SubwooferRouting: Profile \"missing.swxt.json\"") },
		// The no-op delay. The engine builds no filter for it, but the card
		// must still open the knob editor - this exact line (the insert
		// template's default) used to collapse to the raw body. Appended last
		// (mid-list insertion renumbers every following scene).
		commandRow("delay_zero", "Delay"),
		// The NewChannel card: declared virtual channels as chips, and a line
		// the engine refuses on any device (a leading digit and ALL), whose
		// chips take the danger colour over the validation line. The gallery
		// has no device, so a device channel name would not be judged. Appended
		// last (mid-list insertion renumbers every following scene).
		commandRow("newchannel", "NewChannel"),
		{ QStringLiteral("newchannel_invalid"), QStringLiteral("NewChannel: VC 2X ALL") },
		// The Send card: a routed line to a receiving endpoint, one to an
		// endpoint whose Send option is off (the card says what that means),
		// and the picker's empty template. Appended last.
		commandRow("send", "Send"),
		{ QStringLiteral("send_noreceive"), QStringLiteral("Send: {0d6a0000-0000-4000-8000-000000000003} L=L Mode=Replace Compensate=false") },
		{ QStringLiteral("send_empty"), FilterCommandCatalog::insertedLine(QStringLiteral("Send")) }
	};
	// Fixture-gated VST bus scenes, appended last (mid-list insertion
	// renumbers every following scene against the stored baseline).
	appendVstBusRows(rows);
	// The channel fill's two other shapes, beside vst_slotfill in meaning:
	// one side only (the output stays Auto, so the block has one row and
	// no fold), and two different slot lists (5.1 in, 7.1 out), where the
	// columns cannot align and each row prints its own roles. Appended after
	// the fixture rows, the true end of the list, so no earlier scene is
	// renumbered.
	rows.append({ QStringLiteral("vst_slotfill_inonly"), QStringLiteral(
		"VSTPlugin: Library example.vst3 Input 5.1 InputChannels L,R,C,-,SL,SR Output Auto") });
	rows.append({ QStringLiteral("vst_slotfill_mixed"), QStringLiteral(
		"VSTPlugin: Library example.vst3 Input 5.1 InputChannels L,R,C,LFE,SL,SR"
		" Output 7.1 OutputChannels L,R,C,-,RL,RR,SL,SR") });
	// A healthy linked Subwoofer Routing profile (the fixture file
	// buildReferenceFiles writes under Surround\): the folder button and the
	// location line beside the embedded and missing rows. Appended at the
	// true end, so no earlier scene is renumbered.
	rows.append({ QStringLiteral("subwooferrouting_linked"),
		QStringLiteral("SubwooferRouting: Profile Surround\\front-rear-41.swxt.json") });
	// The Dither card: the picker template, a fixed depth, a depth outside
	// Auto/16/24 (its own checked chip, so the card shows what the file
	// says), a hand-written Off line (the card has no Off chip, since the
	// row's switch turns dither off, so no algorithm chip is checked and the
	// depth row is greyed), and a depth the engine refuses (no depth chip
	// checked, the engine's message on the validation line).
	// Appended at the true end, so no earlier scene is renumbered.
	rows.append(commandRow("dither_tpdf_auto", "Dither"));
	rows.append({ QStringLiteral("dither_njad_16"), QStringLiteral("Dither: NJAD 16") });
	rows.append({ QStringLiteral("dither_other_depth"), QStringLiteral("Dither: Naturalize 20") });
	rows.append({ QStringLiteral("dither_off"), QStringLiteral("Dither: Off") });
	rows.append({ QStringLiteral("dither_invalid"), QStringLiteral("Dither: TPDF 40") });
	// The SpatialObjects card. The gallery has no engine, so each line gets
	// a fixed picture (SpatialObjectsCardEditor::useGalleryPictures): objects
	// in motion over a 7.1.4 bed, nothing arriving, a second moment with the
	// low-end correction and a level set, speakers the line lists itself
	// while Windows plays the sound, and a layout the engine refuses.
	// Appended at the true end, so no earlier scene is renumbered.
	rows.append(commandRow("spatial_714_receiving", "SpatialObjects"));
	rows.append({ QStringLiteral("spatial_51_idle"), QStringLiteral("SpatialObjects: Layout 5.1") });
	rows.append({ QStringLiteral("spatial_916_lowend"),
		QStringLiteral("SpatialObjects: Layout 9.1.6 LowFrequency 0.5 Gain -3 dB") });
	rows.append({ QStringLiteral("spatial_written_speakers"), QStringLiteral(
		"SpatialObjects: Speakers L -30 0 R 30 0 SL -110 0 SR 110 0 TL -70 40 TR 70 40") });
	rows.append({ QStringLiteral("spatial_invalid"), QStringLiteral("SpatialObjects: Layout 3.0") });
	// The effect cards: each command as the picker inserts it, Harmonics with
	// every knob at an end (From at 0 Hz, the whole signal), and a line the
	// engine refuses, which opens on the defaults under the engine's message.
	// Appended at the true end, so no earlier scene is renumbered.
	rows.append(commandRow("effect_contour", "Contour"));
	rows.append(commandRow("effect_bassshape", "BassShape"));
	rows.append(commandRow("effect_treblelift", "TrebleLift"));
	rows.append(commandRow("effect_harmonics", "Harmonics"));
	rows.append(commandRow("effect_stereowidth", "StereoWidth"));
	rows.append({ QStringLiteral("effect_harmonics_extremes"), QStringLiteral("Harmonics: Amount=100% Drive=6dB From=0Hz") });
	rows.append({ QStringLiteral("effect_invalid"), QStringLiteral("TrebleLift: Amount=loud") });
	// The compressor has the most knobs of any card. The second one spells
	// values beyond the knobs, with the longest texts its fields show.
	rows.append(commandRow("effect_compressor", "Compressor"));
	rows.append({ QStringLiteral("effect_compressor_extremes"), QStringLiteral("Compressor: Threshold -72.25 dB Ratio 30 Attack 0 ms Release 2500 ms") });
	rows.append(commandRow("effect_limiter", "Limiter"));
	rows.append({ QStringLiteral("effect_bassshape_compressed"), QStringLiteral("BassShape: Mode=Punch Amount=100% Compression=100%") });
	// A delay between two samples, which shows more decimals than the others.
	// Appended at the true end, so no earlier scene is renumbered.
	rows.append({ QStringLiteral("delay_between_samples"), QStringLiteral("Delay: 1.0227 ms") });
	// The Loudness card, and an Eval line, which has the raw-text body the If
	// line has. Appended at the true end, so no earlier scene is renumbered.
	rows.append(commandRow("loudness", "LoudnessCorrection"));
	rows.append(commandRow("eval", "Eval"));
	return rows;
}
}
