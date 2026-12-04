/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QObject>
#include <QString>

// Whether audio is being processed, and the one control the phone shell
// gives the user over it. The Android implementation lives elsewhere; the
// shell only talks to this interface.
class ProcessingControl : public QObject
{
	Q_OBJECT
public:
	enum class State { Off, ShizukuMissing, ShizukuNotRunning, ShizukuPermissionNeeded, Starting, On, Failed };
	using QObject::QObject;
	virtual State state() const = 0;
	virtual QString detail() const = 0;   // failure reason; empty otherwise
	virtual void start() = 0;
	virtual void stop() = 0;
	virtual void requestPermission() = 0;
	// Shizuku is not installed / is installed but not running: take the user
	// to it. Nothing to do where there is no Shizuku (the host preview).
	virtual void setUpShizuku() {}
	virtual void openShizuku() {}
	// Turn processing back on when the phone (or Shizuku) restarts, if the
	// user left it on. Only where there is a processing service to resume.
	virtual bool hasResumeSetting() const { return false; }
	virtual bool resumeAfterRestart() const { return false; }
	virtual void setResumeAfterRestart(bool) {}
signals:
	void changed();
};

// The host preview's stand-in: holds whatever state PhoneShots sets, and
// walks Off -> Starting -> On -> Off when the toggle is used.
class PreviewProcessingControl : public ProcessingControl
{
	Q_OBJECT
public:
	using ProcessingControl::ProcessingControl;
	State state() const override;
	QString detail() const override;
	void start() override;
	void stop() override;
	void requestPermission() override;
	bool hasResumeSetting() const override { return true; }
	bool resumeAfterRestart() const override { return resume; }
	void setResumeAfterRestart(bool on) override { resume = on; }
	void setState(State state, const QString& detail = QString());

private:
	State current = State::Off;
	QString failure;
	bool resume = true;
};

// Platforms without a processing service report Off, and every request
// does nothing.
class UnavailableProcessingControl : public ProcessingControl
{
	Q_OBJECT
public:
	using ProcessingControl::ProcessingControl;
	State state() const override;
	QString detail() const override;
	void start() override;
	void stop() override;
	void requestPermission() override;
};

ProcessingControl* createProcessingControl(QObject* parent);
