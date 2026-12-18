/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2026  115dkk

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "EditorLogicTestSupport.h"

#include "Editor/helpers/SndfilePath.h"

#include <cmath>
#include <vector>

#include <QTemporaryDir>

#include "audio/io/SndfileRAII.h"
#include "Editor/widgets/cards/ConvolutionFileInfo.h"
#include "Editor/widgets/cards/IrRateVerdict.h"
#include "Editor/widgets/cards/ReferenceCardView.h"
#include "Editor/widgets/cards/ReferencePresence.h"
#include "Editor/widgets/cards/ReferenceProbeRequests.h"

TEST_CASE(EditorLogicTests, testConvolutionDurationRejectsAZeroSampleRate)
{
	expectNear(ConvolutionFileInfo::durationMilliseconds(48000, 0), 0.0, 1e-12,
		"a file with no sample rate has zero display duration");
	expectNear(ConvolutionFileInfo::durationMilliseconds(48000, 48000), 1000.0, 1e-12,
		"a valid sample rate produces the duration in milliseconds");
}

// A card asks about its file off the UI thread (audit #467 TD-59); these pin
// which answers still reach it.
TEST_CASE(EditorLogicTests, testReferenceProbeDropsAStaleAnswer)
{
	ReferenceProbeRequests requests;
	expectTrue(requests.begin(QStringLiteral("a.wav")), "the first question starts a probe");
	expectTrue(requests.begin(QStringLiteral("b.wav")), "the user typed on: a new path starts its own probe");
	expectFalse(requests.finish(QStringLiteral("a.wav")), "the answer for the path no longer shown is dropped");
	expectTrue(requests.finish(QStringLiteral("b.wav")), "the answer for the shown path is delivered");

	expectTrue(requests.begin(QStringLiteral("c.wav")), "a third path starts a probe");
	requests.clear();
	expectFalse(requests.finish(QStringLiteral("c.wav")),
		"once the card asks about nothing (the file went missing), a late answer is dropped");
}

TEST_CASE(EditorLogicTests, testReferenceProbeDeliversTheCurrentAnswerOnce)
{
	ReferenceProbeRequests requests;
	expectTrue(requests.begin(QStringLiteral("a.wav")), "the question starts a probe");
	expectTrue(requests.finish(QStringLiteral("a.wav")), "its answer is delivered");
	expectFalse(requests.finish(QStringLiteral("a.wav")), "and only once");
	expectTrue(requests.begin(QStringLiteral("a.wav")), "asking again after the answer probes again");
}

TEST_CASE(EditorLogicTests, testReferenceProbeCoalescesARepeatedQuestion)
{
	ReferenceProbeRequests requests;
	expectTrue(requests.begin(QStringLiteral("a.wav")), "the question starts a probe");
	expectFalse(requests.begin(QStringLiteral("a.wav")), "the same path asked again while in flight is not probed twice");
	expectTrue(requests.begin(QStringLiteral("b.wav")), "another path starts its probe");
	expectFalse(requests.begin(QStringLiteral("a.wav")), "returning to a path still in flight waits for that probe");
	expectFalse(requests.finish(QStringLiteral("b.wav")), "the path left behind is stale");
	expectTrue(requests.finish(QStringLiteral("a.wav")), "the coalesced probe answers the current request");
}

// Whether the file exists is asked off the UI thread too (audit #467 TD-59);
// these pin what the card knows meanwhile and which answers it keeps.
TEST_CASE(EditorLogicTests, testReferencePresenceIsUnknownUntilAnswered)
{
	ReferencePresence presence;
	expectTrue(presence.answerFor(QStringLiteral("a.wav")) == ReferencePresence::Answer::Unknown,
		"nothing is known before the card asks");
	expectTrue(presence.begin(QStringLiteral("a.wav")), "the first question starts a probe");
	expectTrue(presence.answerFor(QStringLiteral("a.wav")) == ReferencePresence::Answer::Unknown,
		"while the probe runs the card is still checking");
	expectTrue(presence.finish(QStringLiteral("a.wav"), true), "the answer for the shown path is kept");
	expectTrue(presence.answerFor(QStringLiteral("a.wav")) == ReferencePresence::Answer::Present,
		"the kept answer says the file exists");
	expectFalse(presence.begin(QStringLiteral("a.wav")), "a known answer needs no second probe");

	ReferencePresence absent;
	absent.begin(QStringLiteral("b.wav"));
	expectTrue(absent.finish(QStringLiteral("b.wav"), false), "a missing answer is kept as well");
	expectTrue(absent.answerFor(QStringLiteral("b.wav")) == ReferencePresence::Answer::Missing,
		"the kept answer says the file is missing");
}

TEST_CASE(EditorLogicTests, testReferencePresenceDropsAnAnswerForAReplacedPath)
{
	ReferencePresence presence;
	expectTrue(presence.begin(QStringLiteral("a.wav")), "the first path starts a probe");
	expectTrue(presence.begin(QStringLiteral("b.wav")), "the user typed on: the new path starts its own probe");
	expectFalse(presence.finish(QStringLiteral("a.wav"), true), "the answer for the replaced path is dropped");
	expectTrue(presence.answerFor(QStringLiteral("a.wav")) == ReferencePresence::Answer::Unknown,
		"a dropped answer is not remembered");
	expectTrue(presence.answerFor(QStringLiteral("b.wav")) == ReferencePresence::Answer::Unknown,
		"nor does it answer for the shown path");
	expectTrue(presence.finish(QStringLiteral("b.wav"), false), "the shown path's answer is kept");
	expectTrue(presence.answerFor(QStringLiteral("b.wav")) == ReferencePresence::Answer::Missing,
		"and it is the shown path's answer");
}

TEST_CASE(EditorLogicTests, testReferencePresenceCoalescesARepeatedQuestion)
{
	ReferencePresence presence;
	expectTrue(presence.begin(QStringLiteral("a.wav")), "the question starts a probe");
	expectFalse(presence.begin(QStringLiteral("a.wav")), "asked again while it runs, no second probe starts");
	expectTrue(presence.finish(QStringLiteral("a.wav"), true), "the one probe answers the repeated question");
	expectFalse(presence.finish(QStringLiteral("a.wav"), true), "and answers it only once");
}

TEST_CASE(EditorLogicTests, testReferencePresenceForgetsWhenThePathChanges)
{
	ReferencePresence presence;
	presence.begin(QStringLiteral("a.wav"));
	presence.finish(QStringLiteral("a.wav"), true);
	expectTrue(presence.begin(QStringLiteral("b.wav")), "another path is unknown and probed");
	expectTrue(presence.begin(QStringLiteral("a.wav")), "back on the first path, its old answer is gone");
	expectTrue(presence.answerFor(QStringLiteral("a.wav")) == ReferencePresence::Answer::Unknown,
		"the card checks the first path again");

	ReferencePresence chosen;
	chosen.begin(QStringLiteral("c.wav"));
	chosen.finish(QStringLiteral("c.wav"), false);
	chosen.forget();
	expectTrue(chosen.answerFor(QStringLiteral("c.wav")) == ReferencePresence::Answer::Unknown,
		"the user chose the same path again: the old answer is forgotten");
	expectTrue(chosen.begin(QStringLiteral("c.wav")), "and the path is probed again");
}

TEST_CASE(EditorLogicTests, testReferencePresenceClearDropsARunningAnswer)
{
	ReferencePresence presence;
	expectTrue(presence.begin(QStringLiteral("a.wav")), "the question starts a probe");
	presence.clear();
	expectFalse(presence.finish(QStringLiteral("a.wav"), true),
		"once the card asks about nothing, the late answer is dropped");
	expectTrue(presence.answerFor(QStringLiteral("a.wav")) == ReferencePresence::Answer::Unknown,
		"and nothing is remembered from it");

	// A card that knows its file is missing asks the audio service nothing
	// and says so (askNothing); that must not send it back to checking.
	ReferencePresence known;
	known.begin(QStringLiteral("b.wav"));
	known.finish(QStringLiteral("b.wav"), false);
	known.clear();
	expectTrue(known.answerFor(QStringLiteral("b.wav")) == ReferencePresence::Answer::Missing,
		"clear keeps the answer already known for the shown path");
}

TEST_CASE(EditorLogicTests, testReferenceCardDerivesSharedPresentationState)
{
	ReferenceCardState state;
	state.missing = true;
	state.editText = QStringLiteral("  impulses\\room.wav  ");
	state.statusSeverity = ReferenceCardState::Severity::Critical;

	expectTrue(referenceCardNeedsLocate(state), QStringLiteral("a written missing reference needs Locate"));
	expectEqual(
		referenceCardSeverityName(state.statusSeverity),
		QStringLiteral("critical"),
		QStringLiteral("critical severity has one shared property token"));

	state.editText = QStringLiteral("   ");
	expectFalse(referenceCardNeedsLocate(state), QStringLiteral("an empty reference is unconfigured, not locatable"));
	expectEqual(
		referenceCardSeverityName(ReferenceCardState::Severity::None),
		QStringLiteral("none"),
		QStringLiteral("quiet state has one shared property token"));
}

// The convolution cards show what the engine does with a file at another
// rate than the device: the added time exists for a padded conversion only.
TEST_CASE(EditorLogicTests, testIrRateAddedTimeIsShownForAPaddedConversionOnly)
{
	expectEqual(IrRateVerdict::addedMilliseconds({IrConversionKind::Padded, 116}, 48000), QStringLiteral("2.42"),
		"116 frames at 48000 Hz read as 2.42 ms");
	expectEqual(IrRateVerdict::addedMilliseconds({IrConversionKind::Centred, 0}, 48000), QString(),
		"a centred conversion adds no time");
	expectEqual(IrRateVerdict::addedMilliseconds({IrConversionKind::MinimumPhase, 0}, 48000), QString(),
		"a minimum-phase conversion adds no time");
	expectEqual(IrRateVerdict::addedMilliseconds({}, 48000), QString(), "no verdict adds no time");
	expectEqual(IrRateVerdict::addedMilliseconds({IrConversionKind::Padded, 116}, 0), QString(),
		"without a device rate there is no time to show");
}

TEST_CASE(EditorLogicTests, testIrRateReadsOnlyFilesWithinItsLimits)
{
	expectTrue(IrRateVerdict::readsSamples(4410, 2), "a short stereo file is read");
	expectFalse(IrRateVerdict::readsSamples(0, 1), "an empty file is not read");
	expectFalse(IrRateVerdict::readsSamples(100, 0), "a file without channels is not read");
	expectTrue(IrRateVerdict::readsSamples(IrRateVerdict::kMaxFrames, 1), "the longest file is read");
	expectFalse(IrRateVerdict::readsSamples(IrRateVerdict::kMaxFrames + 1, 1), "a longer file is not read");
	expectFalse(IrRateVerdict::readsSamples(IrRateVerdict::kMaxFrames, 16),
		"a file with more samples than the limit is not read");
}

TEST_CASE(EditorLogicTests, testIrRateCacheKeepsAVerdictPerFileTimeAndRate)
{
	IrRateVerdict::Cache cache;
	const QString key = IrRateVerdict::Cache::keyFor(QStringLiteral("C:\\ir.wav"), 1000, 48000);
	expectTrue(key != IrRateVerdict::Cache::keyFor(QStringLiteral("C:\\ir.wav"), 2000, 48000),
		"a file written again is another question");
	expectTrue(key != IrRateVerdict::Cache::keyFor(QStringLiteral("C:\\ir.wav"), 1000, 96000),
		"another device rate is another question");
	expectTrue(cache.find(key) == nullptr, "nothing is known before the first answer");
	cache.store(key, {IrConversionKind::Padded, 116});
	const IrConversionVerdict* known = cache.find(key);
	expectTrue(known != nullptr && known->kind == IrConversionKind::Padded && known->addedDelayFrames == 116,
		"the stored verdict is found again");

}

// A classification off the UI thread answers every card that asked while it
// ran (a second card on the file, a card rebuilt by a skin switch), each once.
TEST_CASE(EditorLogicTests, testIrRateCacheAnswersEveryWaitingCardOnce)
{
	IrRateVerdict::Cache cache;
	const QString key = IrRateVerdict::Cache::keyFor(QStringLiteral("C:\\ir.wav"), 1000, 48000);
	int first = 0;
	int second = 0;
	int cardA = 0;
	int cardB = 0;
	expectTrue(cache.wait(key, &cardA, [&first]() { first++; }), "the first card starts the classification");
	expectFalse(cache.wait(key, &cardB, [&second]() { second++; }), "a second card waits for the same one");
	expectFalse(cache.wait(key, &cardA, [&first]() { first += 10; }),
		"the first card asking again replaces its request instead of adding one");
	cache.finish(key, {IrConversionKind::Padded, 116});
	expectEqual(first, 10, "the first card hears once, through its latest request");
	expectEqual(second, 1, "the second card hears once");
	expectTrue(cache.find(key) != nullptr, "the verdict is kept for the next description");
	cache.finish(key, {IrConversionKind::Padded, 116});
	expectEqual(first + second, 11, "nobody hears twice");
	expectTrue(cache.wait(key, &cardA, []() {}), "a later question starts a new classification");
}

namespace
{
// A mono 16-bit file at 44100 Hz: lead frames of silence, then a decaying
// noise burst from a fixed sequence.
bool writeBurst(const QString& path, int lead)
{
	SF_INFO info = {};
	info.samplerate = 44100;
	info.channels = 1;
	info.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
	sndfile::Handle file(openSndfile(path, SFM_WRITE, &info));
	if (!file)
		return false;
	std::vector<double> samples(4410, 0.0);
	unsigned state = 12345;
	for (int i = lead; i < static_cast<int>(samples.size()); ++i)
	{
		state = state * 1664525u + 1013904223u;
		samples[i] = (static_cast<double>(state >> 8) / 8388608.0 - 1.0) * 0.5 * std::exp(-(i - lead) / 400.0);
	}
	return sf_writef_double(file.get(), samples.data(), static_cast<sf_count_t>(samples.size()))
		== static_cast<sf_count_t>(samples.size());
}
}

TEST_CASE(EditorLogicTests, testIrRateClassifiesTheFileAsTheEngineDoes)
{
	QTemporaryDir directory;
	requireTrue(directory.isValid(), "a scratch directory exists");
	const QString late = directory.filePath(QStringLiteral("late.wav"));
	const QString burst = directory.filePath(QStringLiteral("burst.wav"));
	requireTrue(writeBurst(late, 1024) && writeBurst(burst, 0), "the fixtures are written");

	const std::optional<IrConversionVerdict> centred = IrRateVerdict::classifyFile(late, 48000);
	expectTrue(centred && centred->kind == IrConversionKind::Centred,
		"a response that starts after a quiet lead is converted without moving");
	const std::optional<IrConversionVerdict> padded = IrRateVerdict::classifyFile(burst, 48000);
	expectTrue(padded && padded->kind == IrConversionKind::Padded,
		"a noise burst from frame 0 is padded");
	expectEqual(padded ? IrRateVerdict::addedMilliseconds(*padded, 48000) : QString(), QStringLiteral("2.42"),
		"the padded 44100 Hz file starts 2.42 ms later at 48000 Hz");
	expectFalse(IrRateVerdict::classifyFile(directory.filePath(QStringLiteral("absent.wav")), 48000).has_value(),
		"a file that cannot be opened has no verdict");
}
