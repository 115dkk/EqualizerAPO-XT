/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Which background answer about a card's file still matters (audit #467
	TD-59). A card asks the audio-service question off the UI thread each time
	it shows a file; meanwhile the user may type another path, or the card may
	ask again about the same one. This core decides, without Qt widgets or
	threads, whether a question needs a new probe and whether an answer is
	still the card's current one. Keys are opaque: the caller names what it
	asked about.
*/

#pragma once

#include <functional>
#include <optional>
#include <utility>
#include <QSet>
#include <QString>

#include "Editor/widgets/cards/BackgroundProbe.h"

class ReferenceProbeRequests
{
public:
	// The card now shows key. True when a probe must start; false when one for
	// the same key is already running, whose answer will serve this request.
	bool begin(const QString& key);
	// The card shows something it asks nothing about: answers still running
	// are no longer anyone's.
	void clear();
	// A probe for key finished. True when its answer is for what the card
	// shows now, false when it is stale and must be dropped.
	bool finish(const QString& key);

private:
	QString current;
	bool hasCurrent = false;
	QSet<QString> running;
};

// The last answer about one file, from the background file thread. context
// owns this object.
template<class Answer>
class FileAnswer
{
public:
	// Asks look() about path, then runs answered on the UI thread. Another path
	// forgets the answer to the last one; asking about the same path again keeps
	// it until the new answer is there. An empty path asks nothing. Without
	// background, look() runs inside this call and answered does not run.
	void ask(QObject* context, const QString& path, std::function<Answer()> look, std::function<void()> answered,
		bool background = true)
	{
		if (path != asked)
		{
			asked = path;
			answer.reset();
		}
		if (path.isEmpty())
			requests.clear();
		else if (!background)
			answer = look();
		else if (requests.begin(path))
			BackgroundProbe::runFor(BackgroundProbe::Kind::File, context, std::move(look),
				[this, path, answered = std::move(answered)](const Answer& found) {
					if (!requests.finish(path))
						return;
					answer = found;
					answered();
				});
	}
	// Nothing until the file thread answered about the path asked last.
	const std::optional<Answer>& known() const { return answer; }

private:
	ReferenceProbeRequests requests;
	QString asked;
	std::optional<Answer> answer;
};

// audit #669 TD-59: context owns this state. Only a confirmed access
// failure on the current path warrants a warning.
class LibraryAccessProbe
{
public:
	void check(QObject* context, const QString& path, std::function<bool()> readable, std::function<void()> answered);
	bool unreadable() const { return denied.known().value_or(false); }

private:
	FileAnswer<bool> denied;
};
