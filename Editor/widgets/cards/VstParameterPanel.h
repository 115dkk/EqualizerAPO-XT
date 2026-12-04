/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QList>
#include <QObject>
#include <QString>

class QWidget;

// GUI-thread interface. The vst-audio ABI uses normalized parameter values
// (0.0 to 1.0), not values in the parameter's physical unit.
class VstParameterSource : public QObject
{
	Q_OBJECT
public:
	struct Parameter
	{
		quint32 id = 0;
		QString name;
		double value = 0.0;
		// A parameter the host refuses to set (read-only, a meter) is listed but not editable.
		bool writable = true;
		// The plug-in's own text for the value and its unit, when the host reports them
		// (the Windows engine host does; the vst-audio host leaves both empty).
		QString display;
		QString unit;
	};
	using QObject::QObject;
	virtual QString title() const = 0;
	virtual QList<Parameter> parameters() const = 0;
	// Returns immediately; parametersChanged() follows worker readback.
	virtual void setParameter(quint32 id, double value) = 0;
	virtual bool busy() const = 0;
signals:
	void parametersChanged();
	void closed();
};

bool vstParameterPanelAvailable();
bool openVstParameterPanel(QWidget* parent, VstParameterSource* source);
