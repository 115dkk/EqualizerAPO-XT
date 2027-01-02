/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The filter command catalog is the one table behind the card identities,
	the pictograms, the picker descriptions and the add-picker template
	roster. These tests pin the properties that used to fail silently when
	the vocabulary lived in four tables: a command without an icon, a
	template that does not parse as its command, a command missing from the
	picker, an icon resource naming a file that does not exist.
*/

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QSet>

#include "Editor/gallery/GalleryRows.h"
#include "Editor/preview/PhoneShotLines.h"
#include "Editor/widgets/FilterCardKind.h"
#include "Editor/widgets/FilterCardModel.h"
#include "Editor/widgets/FilterCommandCatalog.h"
#include "Editor/vst/VstChunkScan.h"

#include "EditorLogicTestSupport.h"

namespace
{
QString commandWordOfTemplate(const FilterCommandCatalog::TemplateEntry& entry)
{
	switch (entry.kind)
	{
	case FilterCommandCatalog::TemplateKind::GraphicEQBands15:
	case FilterCommandCatalog::TemplateKind::GraphicEQBands31:
		return QStringLiteral("GraphicEQ");
	case FilterCommandCatalog::TemplateKind::SubwooferRoutingDefaultState:
		return QStringLiteral("SubwooferRouting");
	case FilterCommandCatalog::TemplateKind::Literal:
		break;
	}
	const QString line = QLatin1String(entry.line);
	if (line.startsWith(QLatin1Char('#')))
		return QStringLiteral("#");
	const int colon = line.indexOf(QLatin1Char(':'));
	return (colon > 0 ? line.left(colon) : line).trimmed();
}
}

TEST_CASE(EditorLogicTests, testFilterCommandCatalogRoster)
{
	const QList<FilterCommandCatalog::CommandEntry>& entries = FilterCommandCatalog::commands();
	requireEqual(int(entries.size()), 33, "the catalog covers every decorated command");

	QSet<QString> keywords;
	for (const FilterCommandCatalog::CommandEntry& entry : entries)
	{
		const QString keyword = QLatin1String(entry.keyword);
		expectFalse(keywords.contains(keyword), "keyword appears once: " + keyword);
		keywords.insert(keyword);
		expectTrue(entry.type != nullptr && entry.type[0] != '\0', "type set for " + keyword);
		expectTrue(entry.badge != nullptr && entry.badge[0] != '\0', "badge set for " + keyword);
		expectTrue(entry.icon != nullptr && entry.icon[0] != '\0', "icon set for " + keyword);
		expectTrue(entry.title != nullptr && entry.title[0] != '\0', "title set for " + keyword);
		const QString color = QLatin1String(entry.color);
		expectTrue(color.startsWith(QLatin1Char('#')) && color.size() == 7,
			"accent is a #rrggbb hex for " + keyword);
	}

	// The lookups: canonical spelling is case-sensitive (a lowercase
	// "preamp:" is a note, matching the engine); the icon/picker word
	// lookup is case-insensitive and accepts the comment alias.
	expectTrue(FilterCommandCatalog::entryForKeyword(QStringLiteral("Preamp")) != nullptr,
		"canonical lookup finds Preamp");
	expectTrue(FilterCommandCatalog::entryForKeyword(QStringLiteral("preamp")) == nullptr,
		"canonical lookup stays case-sensitive");
	const FilterCommandCatalog::CommandEntry* upper
		= FilterCommandCatalog::entryForCommandWord(QStringLiteral("PREAMP"));
	requireTrue(upper != nullptr, "word lookup is case-insensitive");
	expectEqual(QLatin1String(upper->keyword), QStringLiteral("Preamp"), "word lookup lands on the row");
	const FilterCommandCatalog::CommandEntry* comment
		= FilterCommandCatalog::entryForCommandWord(QStringLiteral("comment"));
	requireTrue(comment != nullptr, "the comment alias resolves");
	expectEqual(QLatin1String(comment->keyword), QStringLiteral("#"), "comment alias lands on the # row");

	// The two deliberate type collisions: the convolution siblings and the
	// If family share one card type and split by badge.
	const FilterCommandCatalog::CommandEntry* conv = FilterCommandCatalog::entryForKeyword(QStringLiteral("Convolution"));
	const FilterCommandCatalog::CommandEntry* mconv = FilterCommandCatalog::entryForKeyword(QStringLiteral("MultiConvolution"));
	requireTrue(conv != nullptr && mconv != nullptr, "both convolution rows exist");
	expectEqual(QLatin1String(conv->type), QLatin1String(mconv->type), "convolution siblings share the card type");
	expectTrue(QLatin1String(conv->badge) != QLatin1String(mconv->badge), "convolution siblings split by badge");
	for (const char* branch : { "If", "ElseIf", "Else", "EndIf" })
	{
		const FilterCommandCatalog::CommandEntry* entry = FilterCommandCatalog::entryForKeyword(QLatin1String(branch));
		requireTrue(entry != nullptr, "If-family row exists");
		expectEqual(QLatin1String(entry->type), QStringLiteral("if"), "If family shares the card type");
	}
}

// Every catalogued type names a kind, so no command falls into the Unknown
// branches the skins keep for a type nobody decided (audit #669 TD-163:
// Matrix printed five newer kinds with the remark letter R). The kind table
// spells each kind once, and that spelling maps back to the kind.
TEST_CASE(EditorLogicTests, testFilterCommandCatalogTypesHaveKinds)
{
	for (const FilterCommandCatalog::CommandEntry& entry : FilterCommandCatalog::commands())
	{
		const QString type = QLatin1String(entry.type);
		expectTrue(filterCardKindFromType(type) != FilterCardKind::Unknown,
			QStringLiteral("catalog type '%1' (%2) maps to a kind").arg(type, QLatin1String(entry.keyword)));
	}
	QSet<QString> types;
	for (const FilterCardKindName& entry : filterCardKindNames())
	{
		const QString type = QLatin1String(entry.type);
		expectFalse(types.contains(type), "kind type appears once: " + type);
		types.insert(type);
		expectTrue(filterCardKindFromType(type) == entry.kind, "kind type maps back: " + type);
		expectEqual(filterCardKindType(entry.kind), type, "kind spells its type: " + type);
	}
	expectEqual(filterCardKindType(FilterCardKind::Unknown), QString(), "Unknown has no type");
}

TEST_CASE(EditorLogicTests, testFilterCommandCatalogIconsExistOnDisk)
{
	// Resource paths are asserted as strings elsewhere; this pins that every
	// named SVG exists in the icon set and is listed in Editor.qrc. The Editor
	// loads it as ":/icons/modern/<name>.svg", so a file on disk that the qrc
	// does not list is as missing at run time as no file at all (audit #348
	// TD-71: the test used to look at the disk only).
	QDir repoRoot(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath());
	requireTrue(repoRoot.cdUp(), "catalog test reaches the tests directory");
	requireTrue(repoRoot.cdUp(), "catalog test reaches the repository root");

	QFile qrcFile(repoRoot.filePath(QStringLiteral("Editor/Editor.qrc")));
	requireTrue(qrcFile.open(QIODevice::ReadOnly | QIODevice::Text), "Editor.qrc can be read");
	const QString qrcText = QString::fromUtf8(qrcFile.readAll());
	// The resource name is the alias when there is one, the file path when
	// not; Editor.qrc has the one prefix "/".
	QSet<QString> resourceNames;
	static const QRegularExpression fileEntry(
		QStringLiteral("<file(?:\\s+alias=\"([^\"]*)\")?\\s*>([^<]*)</file>"));
	for (QRegularExpressionMatchIterator it = fileEntry.globalMatch(qrcText); it.hasNext();)
	{
		const QRegularExpressionMatch match = it.next();
		resourceNames.insert(match.captured(1).isEmpty() ? match.captured(2).trimmed() : match.captured(1));
	}
	requireTrue(!resourceNames.isEmpty(), "Editor.qrc lists resources");

	auto expectIconFile = [&repoRoot, &resourceNames](const char* baseName) {
		const QString resource = QStringLiteral("icons/modern/%1.svg").arg(QLatin1String(baseName));
		const QString path = repoRoot.filePath(QStringLiteral("Editor/") + resource);
		expectTrue(QFileInfo::exists(path), "icon file exists: " + path);
		expectTrue(resourceNames.contains(resource), "icon is listed in Editor.qrc: " + resource);
	};
	for (const FilterCommandCatalog::CommandEntry& entry : FilterCommandCatalog::commands())
		expectIconFile(entry.icon);
	for (const FilterCommandCatalog::BiquadCurveEntry& curve : FilterCommandCatalog::biquadCurves())
		expectIconFile(curve.icon);
}

TEST_CASE(EditorLogicTests, testFilterCommandCatalogTemplateRoster)
{
	const QList<FilterCommandCatalog::TemplateEntry>& templates = FilterCommandCatalog::pickerTemplates();
	requireEqual(int(templates.size()), 43, "the picker roster holds every template");

	// The unnamed General group leads every picker: Comment first, because
	// Return inserts the first entry and a gallery check picks it, and then
	// Include, which needs no scrolling there.
	expectEqual(commandWordOfTemplate(templates[0]), QStringLiteral("#"), "Comment is the first template");
	expectEqual(commandWordOfTemplate(templates[1]), QStringLiteral("Include"), "Include is the second template");

	// Every template resolves to a command the engine (or the comment card)
	// recognizes - a template whose line does not parse as its command would
	// insert a dead row.
	for (const FilterCommandCatalog::TemplateEntry& entry : templates)
	{
		const QString word = commandWordOfTemplate(entry);
		if (word == QStringLiteral("#"))
			continue;
		expectEqual(FilterCardModel::canonicalCommand(word), word,
			"template parses as its command: " + QString::fromUtf8(entry.name));
	}

	// Completeness the old four-table split could silently lose: every
	// catalogued command is reachable from the picker.
	QSet<QString> templateCommands;
	for (const FilterCommandCatalog::TemplateEntry& entry : templates)
		templateCommands.insert(commandWordOfTemplate(entry));
	for (const FilterCommandCatalog::CommandEntry& entry : FilterCommandCatalog::commands())
	{
		const QString keyword = QLatin1String(entry.keyword);
		expectTrue(templateCommands.contains(keyword),
			"command has a picker template: " + keyword);
	}

	// The section walk: grouped, in the intended order, with Control and
	// Branching closing the list. Translate() falls back to the source text
	// here because the test installs no translator.
	QStringList sectionOrder;
	for (const FilterCommandCatalog::TemplateEntry& entry : templates)
	{
		const QString section = FilterCommandCatalog::templatePath(entry).join(QStringLiteral(" / "));
		if (sectionOrder.isEmpty() || sectionOrder.last() != section)
			sectionOrder.append(section);
	}
	const QStringList expectedSections = {
		QString(),
		QStringLiteral("Basic filters"),
		QStringLiteral("Parametric filters"),
		QStringLiteral("Phase & Time"),
		QStringLiteral("Graphic equalizers"),
		QStringLiteral("Advanced filters"),
		QStringLiteral("Effects"),
		QStringLiteral("Plugins"),
		QStringLiteral("Speaker management"),
		QStringLiteral("Control"),
		QStringLiteral("Branching")
	};
	expectEqual(sectionOrder, expectedSections,
		"sections appear grouped and in the intended order");
}

// A command without a scene is left out of the skin review, the close/save
// sweep and the phone check, and until this test nothing said so (audit #711
// TD-209): Loudness correction and Eval had no gallery row, Dither and Spatial
// objects no line on the phone.
TEST_CASE(EditorLogicTests, testEveryCommandHasItsScenes)
{
	const auto commandOf = [](const QString& line) {
		return line.startsWith(QLatin1Char('#')) ? QStringLiteral("#")
			: FilterCardModel::canonicalCommand(line.section(QLatin1Char(':'), 0, 0).trimmed());
	};
	const QString insideTheBlock = QStringLiteral(
		"a branch reads as one only inside its If block, which the gallery's logic scene draws whole");
	const QMap<QString, QString> withoutGalleryRow = {
		{ QStringLiteral("ElseIf"), insideTheBlock },
		{ QStringLiteral("Else"), insideTheBlock },
		{ QStringLiteral("EndIf"), insideTheBlock }
	};

	QMap<QString, int> galleryRows;
	for (const SkinGalleryDetail::GalleryRow& row : SkinGalleryDetail::listedGalleryRows())
	{
		if (row.command.isEmpty())
			continue;
		galleryRows[row.command]++;
		expectEqual(commandOf(row.line), row.command, "the gallery row " + row.name + " shows the command it stands for");
	}
	QSet<QString> onThePhone;
	for (const QString& line : PhoneShots::representativeLines())
		onThePhone.insert(commandOf(line));

	for (const FilterCommandCatalog::CommandEntry& entry : FilterCommandCatalog::commands())
	{
		const QString keyword = QLatin1String(entry.keyword);
		if (withoutGalleryRow.contains(keyword))
			expectEqual(galleryRows.value(keyword), 0, keyword + " needs no exception any more: " + withoutGalleryRow.value(keyword));
		else
			expectEqual(galleryRows.value(keyword), 1, "one gallery row stands for " + keyword);
		expectTrue(onThePhone.contains(keyword), "the phone pictures show " + keyword);
	}
}

// The line a command is shown with is written once: the catalogue's own, or
// the one its picker template inserts.
TEST_CASE(EditorLogicTests, testSceneLinesComeFromTheCatalogue)
{
	expectEqual(FilterCommandCatalog::sceneLine(QStringLiteral("Preamp")), QStringLiteral("Preamp: -6 dB"),
		"a command with a line of its own is shown with it");
	expectEqual(FilterCommandCatalog::insertedLine(QStringLiteral("Preamp")), QStringLiteral("Preamp: 0 dB"),
		"the picker still inserts the neutral line");
	expectEqual(FilterCommandCatalog::sceneLine(QStringLiteral("Limiter")), QStringLiteral("Limiter: Ceiling -3 dB Release 70 ms"),
		"a command without one is shown as the picker inserts it");
	expectEqual(FilterCommandCatalog::insertedLine(QStringLiteral("Else")), QStringLiteral("Else:"),
		"Else is not taken for ElseIf");
	expectEqual(FilterCommandCatalog::sceneLine(QStringLiteral("SubwooferRouting")), QString(),
		"a computed template has no line");
	expectEqual(FilterCommandCatalog::sceneLine(QStringLiteral("preamp")), QString(), "an unknown keyword has no line");
}

TEST_CASE(EditorLogicTests, testFilterCommandCatalogDescriptions)
{
	// Commands shipping without a per-command picker description: only
	// Filter, which describes per response curve instead. Every other
	// command must carry one - Hilbert and Velvet shipped without one until
	// the catalog made the gap visible.
	const QSet<QString> withoutDescription = { QStringLiteral("Filter") };
	for (const FilterCommandCatalog::CommandEntry& entry : FilterCommandCatalog::commands())
	{
		const QString keyword = QLatin1String(entry.keyword);
		if (withoutDescription.contains(keyword))
			expectTrue(FilterCommandCatalog::description(entry).isEmpty(),
				"description gap preserved for " + keyword);
		else
			expectFalse(FilterCommandCatalog::description(entry).isEmpty(),
				"description present for " + keyword);
	}

	requireEqual(int(FilterCommandCatalog::biquadCurves().size()), 8,
		"eight response curves");
	for (const FilterCommandCatalog::BiquadCurveEntry& curve : FilterCommandCatalog::biquadCurves())
		expectFalse(FilterCommandCatalog::curveDescription(curve).isEmpty(),
			"curve description present: " + QLatin1String(curve.code));
	expectEqual(QLatin1String(FilterCommandCatalog::biquadCurves().first().code),
		QStringLiteral("PK"), "PK leads the curve walk (badge fallback order)");
	expectFalse(FilterCommandCatalog::firstOrderAllPassDescription().isEmpty(),
		"the first-order all-pass has its dedicated wording");
}

TEST_CASE(EditorLogicTests, testFilterCommandCatalogChannelSelectionTargets)
{
	// The commands the engine narrows to the enclosing Channel: selection,
	// which is what lets a card inherit the selection's channel badges.
	const QSet<QString> targets = {QStringLiteral("Preamp"), QStringLiteral("Delay"),
		QStringLiteral("Compressor"), QStringLiteral("Limiter"),
		QStringLiteral("Velvet"), QStringLiteral("Filter"), QStringLiteral("GraphicEQ"),
		QStringLiteral("Include"), QStringLiteral("Convolution"), QStringLiteral("MultiConvolution"),
		QStringLiteral("VSTPlugin"), QStringLiteral("LoudnessCorrection"),
		QStringLiteral("Contour"), QStringLiteral("BassShape"), QStringLiteral("TrebleLift"),
		QStringLiteral("Harmonics"), QStringLiteral("StereoWidth")};
	for (const FilterCommandCatalog::CommandEntry& entry : FilterCommandCatalog::commands())
	{
		const QString keyword = QLatin1String(entry.keyword);
		expectEqual(int(entry.channelSelectionTarget), int(targets.contains(keyword)),
			"channel-selection target flag of " + keyword);
	}
	expectTrue(FilterCommandCatalog::channelSelectionGatesType(QStringLiteral("biquad")),
		"a biquad card inherits the selection");
	expectTrue(FilterCommandCatalog::channelSelectionGatesType(QStringLiteral("convolution")),
		"both convolution siblings inherit the selection");
	expectFalse(FilterCommandCatalog::channelSelectionGatesType(QStringLiteral("copy")),
		"Copy carries its own badges");
	expectFalse(FilterCommandCatalog::channelSelectionGatesType(QStringLiteral("text")),
		"raw text is not gated");

	// The badge pictogram comes from the catalog entry of the card type.
	expectEqual(FilterCommandCatalog::badgeIconResource(QStringLiteral("convolution"), QStringLiteral("MCONV")),
		FilterCommandCatalog::iconResource("multi-convolution"), "MultiConvolution keeps its own pictogram");
	expectEqual(FilterCommandCatalog::badgeIconResource(QStringLiteral("convolution"), QStringLiteral("CONV")),
		FilterCommandCatalog::iconResource("waveform"), "Convolution keeps its pictogram");
	expectEqual(FilterCommandCatalog::badgeIconResource(QStringLiteral("biquad"), QStringLiteral("IIR")),
		FilterCommandCatalog::iconResource("eq-peaking"), "an unparsed biquad falls back to the peaking curve");
	expectEqual(FilterCommandCatalog::badgeIconResource(QStringLiteral("biquad"), QStringLiteral("LSC")),
		FilterCommandCatalog::iconResource("eq-lowshelf"), "a long biquad code folds onto its curve");
	expectEqual(FilterCommandCatalog::badgeIconResource(QStringLiteral("comment"), QStringLiteral("#")),
		FilterCommandCatalog::iconResource("comment-bubble"), "comment rows show the note pictogram");
	expectTrue(FilterCommandCatalog::badgeIconResource(QStringLiteral("text"), QStringLiteral("TXT")).isEmpty(),
		"raw text keeps its monogram");
}

TEST_CASE(EditorLogicTests, testSharedRawBodyAndRoutingViewPredicates)
{
	// The raw-body eligibility rule the five skins used to restate.
	expectTrue(FilterCardModel::hostsSharedRawBody(QStringLiteral("text"), false), "raw text hosts the raw body");
	expectTrue(FilterCardModel::hostsSharedRawBody(QStringLiteral("if"), false), "If family hosts the raw body");
	expectTrue(FilterCardModel::hostsSharedRawBody(QStringLiteral("eval"), false), "Eval hosts the raw body");
	expectTrue(FilterCardModel::hostsSharedRawBody(QStringLiteral("preamp"), true), "dynamic lines are eligible");
	expectFalse(FilterCardModel::hostsSharedRawBody(QStringLiteral("preamp"), false), "static editor rows are not");
	expectFalse(FilterCardModel::hostsSharedRawBody(QStringLiteral("copy"), false), "static Copy is not");

	// The Copy routing-view gate: static factors open the routing view,
	// inline-expression factors keep the raw body.
	const FilterCardDescriptor staticCopy = FilterCardModel::describeLine(QStringLiteral("Copy: L=R"));
	expectTrue(FilterCardModel::opensRoutingView(staticCopy), "a static Copy opens the routing view");
	const FilterCardDescriptor dynamicCopy = FilterCardModel::describeLine(QStringLiteral("Copy: L=`factor`*R"));
	expectTrue(dynamicCopy.dynamicLine, "inline expression detected on the Copy line");
	expectFalse(FilterCardModel::opensRoutingView(dynamicCopy), "a dynamic Copy keeps the raw body");
	const FilterCardDescriptor channel = FilterCardModel::describeLine(QStringLiteral("Channel: all"));
	expectFalse(FilterCardModel::opensRoutingView(channel), "only Copy opens the routing view");
}

TEST_CASE(EditorLogicTests, testVstChunkPathCandidates)
{
	// The scan decodes base64 state text and lifts absolute path spellings;
	// candidates keep duplicates and match order (dedup happens at the
	// warning stage, after the readability filter).
	const QString text = QStringLiteral(
		"prelude C:\\Samples\\My IR (final).wav middle "
		"D:\\Tools\\room.dll again C:\\Samples\\My IR (final).wav end");
	const QByteArray encoded = text.toUtf8().toBase64();
	const std::wstring chunk = QString::fromUtf8(encoded).toStdWString();

	const QStringList candidates = vstChunkPathCandidates(chunk);
	requireEqual(int(candidates.size()), 3, "three path spellings found");
	expectEqual(candidates[0], QStringLiteral("C:\\Samples\\My IR (final).wav"), "first path captured");
	expectEqual(candidates[1], QStringLiteral("D:\\Tools\\room.dll"), "second path captured");
	expectEqual(candidates[2], candidates[0], "duplicates preserved in candidate order");

	expectTrue(vstChunkPathCandidates(L"").isEmpty(), "an empty chunk yields nothing");
	expectTrue(vstChunkPathCandidates(std::wstring(100000, L'A')).isEmpty(),
		"oversized chunks are skipped, not scanned");
	const QByteArray noPaths = QStringLiteral("just settings, no paths").toUtf8().toBase64();
	expectTrue(vstChunkPathCandidates(QString::fromUtf8(noPaths).toStdWString()).isEmpty(),
		"pathless chunks yield nothing");

	// The warning list dedupes; with fixture paths that do not exist on
	// disk it stays empty, pinning the exists() gate.
	expectTrue(vstChunkUnreadablePaths(chunk).isEmpty(),
		"nonexistent candidates never reach the warning list");

	// The injected questions (audit #467 TD-59) take the file system's place.
	const QStringList unreadable = vstChunkUnreadablePaths(chunk,
		[](const QString&) { return true; },
		[](const QString& path) { return path.endsWith(QStringLiteral(".dll")); });
	expectEqual(unreadable, QStringList { QStringLiteral("C:\\Samples\\My IR (final).wav") },
		"an existing unreadable path is listed once, a readable one not at all");
}
