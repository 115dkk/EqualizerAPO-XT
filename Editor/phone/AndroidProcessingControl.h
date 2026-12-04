/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "ProcessingControl.h"

class AndroidProcessingControl : public ProcessingControl
{
	Q_OBJECT
public:
	explicit AndroidProcessingControl(QObject* parent = nullptr);
	~AndroidProcessingControl() override;
	State state() const override;
	QString detail() const override;
	void start() override;
	void stop() override;
	void requestPermission() override;
	void setUpShizuku() override;
	void openShizuku() override;
	bool hasResumeSetting() const override { return registered; }
	bool resumeAfterRestart() const override;
	void setResumeAfterRestart(bool on) override;
	void refresh();

private:
	bool registered = false;
	State current = State::Off;
	QString failure;
};
