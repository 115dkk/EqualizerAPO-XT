/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <functional>

#include <QObject>
#include <QString>
#include <QVector>

#include "Editor/import/ImportManifest.h"
#include "ReferenceCardView.h"
#include "ReferencePresence.h"
#include "ReferenceProbeRequests.h"

class QWidget;

class FileReferenceController : public QObject
{
public:
	FileReferenceController(ReferenceCardKind kind, const QString& writtenPath,
		QObject* parent = nullptr);

	// A card that points at a file hands the controller the two things the
	// whole pick / type / import flow needs, then lets it run that flow
	// (audit #467 TD-40, the convolution cards' former copies): where the
	// configuration is (configPath returns the path of the configuration the
	// line belongs to; leave it empty when the card has no table, and the
	// flows that need one do nothing) and what to do once the reference
	// changed (committed: show the new file and write the line). Plain
	// callbacks instead of a signal keep this class free of moc, so
	// EditorLogicTests can compile it (docs/TestSeams.md).
	void attach(std::function<QString()> configPath, std::function<void()> committed);
	// The file the engine opens for the written text in the attached
	// configuration; empty without one.
	QString resolvedAbsolutePath();
	// Opens the chooser (title and nameFilter say what kind of file the card
	// references) at the current file, or at the configuration's folder while
	// there is none, and commits the picked file.
	void chooseFile(QWidget* parent, const QString& title, const QString& nameFilter);
	// Takes text typed in the card's path editor as the reference and commits.
	void commitWrittenPath(const QString& text);
	// Copies the current file (and what it depends on) into the configuration
	// directory and, when that worked, commits the copy as the reference.
	void importIntoConfigDirectory(QWidget* parent);

	const QString& writtenPath() const;
	const QString& resolvedPath() const;
	void setWrittenPath(const QString& path);
	void setResolvedPath(const QString& path);
	// The file the engine opens for the written text (ConfigFileReference):
	// quotes and %VARIABLES% taken, relative to the configuration's folder.
	void resolveAgainstConfig(const QString& configPath);

	// selectVst3Bundles additionally lets the dialog pick *.vst3 bundle
	// directories as if they were files (FileDialogs::enableVst3BundleSelection).
	QString chooseExistingFile(QWidget* parent, const QString& title,
		const QString& initialPath, const QString& nameFilter,
		const QString& referenceBaseDirectory,
		const QString& selectedFile = QString(),
		bool selectVst3Bundles = false);
	// Takes a file the user picked as this reference: written relative to
	// referenceBaseDirectory by displayPathForBaseDirectory (as picked when
	// that is empty), resolved to the picked file.
	void adoptChosenFile(const QString& selectedPath, const QString& referenceBaseDirectory);
	// The card's state for the written and resolved paths. It does not touch
	// the file system (audit #467 TD-59): whether the file exists is the last
	// answer askPresence got for the current paths, and while there is none
	// the state is checking. An empty written path is missing at once. Under
	// a Policy with probePresenceInBackground off it asks the file system
	// itself, as it always did.
	ReferenceCardState describe(const QString& emptyName) const;
	// Asks whether the resolved file exists on the background probe thread
	// and, when the answer is still for the current paths, keeps it and calls
	// answered on the UI thread, so the card can describe itself again.
	// Answers for paths changed since, after askNothing, or for a controller
	// that is gone are dropped; the same question asked again while its probe
	// runs is answered by that probe. Returns true when nothing had to be
	// asked: the answer is known, there is no path, or the policy answers
	// synchronously. answered never runs inside this call.
	bool askPresence(std::function<void()> answered);
	// Why the audio service will not open absolutePath, or an empty string
	// when it will: first the engine's own rule for where a line's file may
	// be (ConfigPathPolicy, the check it makes when it loads the line), then
	// LOCAL SERVICE's rights on the file.
	static QString audioServiceProblem(const QString& absolutePath, const QString& configPath);
	// Copies the resolved file and what it depends on into
	// importDirectory(configPath, configRoot()) and writes the reference to
	// the copy, read from configPath's folder like a chosen file
	// (displayPathForBaseDirectory). Returns false when nothing was imported.
	bool importIntoConfig(QWidget* parent, const QString& configPath, bool pluginLibrary = false);
	// The files the last successful import placed, so the caller can move
	// what still names an original (an open tab) to its copy. Empty before
	// the first import and after one that failed.
	const QVector<EqAPO::Import::PlacedFile>& lastImport() const;

	// The configuration root the audio service reads config.txt from. The
	// main window sets it once; empty until then (and in the tests that do
	// not set it).
	static void setConfigRoot(const QString& directory);
	static const QString& configRoot();
	// Where importing a file that a line of configPath names puts the copy:
	// the line's own folder while that folder is inside configRoot, or when
	// no root is known; otherwise configRoot itself. A file opened from
	// Downloads used to import "into" Downloads, where the audio service
	// still cannot read it, and the grant for a file already there failed.
	static QString importDirectory(const QString& configPath, const QString& configRoot);

	// The two answers audioServiceProblem can give besides "it will", before
	// they are put into words. audioServiceVerdict touches the file system and
	// asks Windows for the file's security, which can block for a network
	// timeout; askAudioService runs it off the UI thread.
	enum class AudioServiceVerdict
	{
		Opens,
		NotOnLocalDrive,
		NotReadable
	};
	static AudioServiceVerdict audioServiceVerdict(const QString& absolutePath, const QString& configPath);
	// The verdict in words (empty for Opens); call on the UI thread.
	static QString audioServiceProblemText(AudioServiceVerdict verdict);
	// Asks audioServiceProblem's question about absolutePath on the background
	// probe thread (BackgroundProbe, audit #467 TD-59: a line pointing at a
	// disconnected network drive stalled the UI each time its row was built)
	// and calls answer on the UI thread with the problem, empty when there is
	// none. The answer is dropped when the card has asked about another file
	// since, or about nothing (askNothing), and when this controller is gone;
	// the same question asked again while its probe runs is answered by that
	// probe. Until then the card shows its state without a problem. Returns
	// true when answer already ran, which happens when there is nothing to
	// probe (no path, or the audio-service check is off).
	bool askAudioService(const QString& absolutePath, const QString& configPath,
		std::function<void(const QString& problem)> answer);
	// The card shows nothing it asks about: an answer still on its way is
	// dropped (an audio-service answer, and a presence answer; a presence
	// answer already kept stays).
	void askNothing();

	// How the Editor writes a file the user chose, relative to the folder a
	// relative reference is read from: relative unless that means climbing
	// more than one level above it (a path starting with ../../), absolute
	// otherwise. The one rule for every card and legacy row (maintainer
	// decision 2026-09-25, audit #348 open question 2).
	static QString displayPathForBaseDirectory(
		const QString& baseDirectory, const QString& selectedPath);
	// How both VST rows show and write a loaded library's path: the same rule
	// against the default VSTPlugins directory (pluginsDirectory), except that
	// the absolute fallback keeps the library path exactly as given.
	static QString displayPathForLibrary(const QString& libraryPath, const QString& pluginsDirectory);
	// The legacy convolution rows' resolution of a written path: the file the
	// engine opens for path in configPath's line (ConfigFileReference), with
	// '/' separators; empty when path names nothing.
	static QString absolutePathForConfig(const QString& configPath, const QString& path);
	// How a legacy convolution row writes a chosen file: resolved like
	// absolutePathForConfig, then written by displayPathForBaseDirectory
	// against the configuration's folder.
	static QString displayPathForConfigSelection(const QString& configPath, const QString& selectedPath);

	// The plug-in library chooser both VST rows open. It starts at the written
	// path (read against pluginsDirectory) or else in the folder the last
	// library was picked from (vst/lastDir, falling back to pluginsDirectory),
	// lets *.vst3 bundles be picked like files, and remembers the picked
	// file's folder. skinned dresses the dialog in the active skin (the card);
	// the frozen legacy row keeps the stock dialog. Returns the picked file,
	// or an empty string when the dialog was cancelled.
	static QString chooseVstLibrary(QWidget* parent, const QString& title, const QString& nameFilter,
		const QString& writtenPath, const QString& pluginsDirectory, bool skinned);

	// What the file cards decide differently outside the product (audit #467
	// TD-75: the cards read EAPO_SKIN_GALLERY for this). The default is the
	// product's behaviour; the offscreen gallery and the gates built on its
	// fixture install their own at start-up.
	struct Policy
	{
		// Ask whether the audio service may open the file (audioServiceProblem,
		// askAudioService) and offer to import a file kept outside the config
		// directory. The gallery's freshly written scratch files have no
		// meaningful ACL or location story, so it turns this off; its cards
		// then render without waiting for a background answer.
		bool checkAudioService = true;
		// Ask whether the file exists on the background probe thread
		// (askPresence) and show the card as checking until the answer comes.
		// The offscreen gallery turns this off: its scenes must render the
		// same every time, so describe answers synchronously there.
		bool probePresenceInBackground = true;
	};
	static void installPolicy(const Policy& policy);
	static bool checksAudioService();
	static bool probesPresenceInBackground();

private:
	// What askPresence keys its answers by: the written and the resolved
	// path, so a change of either makes the answer unknown again.
	QString presenceKey() const;

	ReferenceProbeRequests probes;
	std::function<void(const QString&)> pendingAnswer;
	ReferencePresence presence;
	std::function<void()> pendingPresence;
	std::function<QString()> configPathSource;
	std::function<void()> onCommitted;
	ReferenceCardKind referenceKind;
	QString written;
	QString resolved;
	QVector<EqAPO::Import::PlacedFile> placedByLastImport;
};
