/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "FilterCardEditorRegistry.h"
#include "Editor/IFilterGUI.h"
#include "filters/DynamicsCommand.h"

#include <QCoreApplication>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QLabel>

namespace
{
class DynamicsCardEditor final : public IFilterGUI
{
public:
	explicit DynamicsCardEditor(const DynamicsCommand& initial) : config(initial)
	{
		auto* grid = new QGridLayout(this);
		grid->setContentsMargins(4, 2, 4, 2);
		auto field = [this, grid](int index, const QString& title, double DynamicsCommand::*member,
			double low, double high, const QString& suffix) {
			auto* spin = new QDoubleSpinBox(this);
			spin->setDecimals(3);
			spin->setRange(low, high);
			spin->setValue(config.*member);
			spin->setSuffix(suffix);
			spin->setKeyboardTracking(false);
			auto* label = new QLabel(title, this);
			label->setBuddy(spin);
			grid->addWidget(label, index / 2, 2 * (index % 2));
			grid->addWidget(spin, index / 2, 2 * (index % 2) + 1);
			connect(spin, &QDoubleSpinBox::valueChanged, this, [this, member](double value) {
				config.*member = value;
				emit updateModel();
			});
		};

		field(0, config.limiter ? QCoreApplication::translate("DynamicsCardEditor", "Ceiling")
			: QCoreApplication::translate("DynamicsCardEditor", "Threshold"),
			&DynamicsCommand::levelDb, -96, 0, QStringLiteral(" dB"));
		if (!config.limiter)
		{
			field(1, QCoreApplication::translate("DynamicsCardEditor", "Ratio"),
				&DynamicsCommand::ratio, 1, 100, QStringLiteral(":1"));
			field(2, QCoreApplication::translate("DynamicsCardEditor", "Attack"),
				&DynamicsCommand::attackMs, 0, 1000, QStringLiteral(" ms"));
		}
		field(config.limiter ? 1 : 3, QCoreApplication::translate("DynamicsCardEditor", "Release"),
			&DynamicsCommand::releaseMs, 1, 5000, QStringLiteral(" ms"));
	}

	void store(QString& command, QString& parameters) override
	{
		command = config.limiter ? QStringLiteral("Limiter") : QStringLiteral("Compressor");
		parameters = QString::fromStdWString(config.serialize());
	}

private:
	DynamicsCommand config;
};

IFilterGUI* createDynamicsCard(FilterTable*, const QString& command, const QString& parameters)
{
	DynamicsCommand config;
	if (!DynamicsCommand::parse(command.toStdWString(), parameters.toStdWString(), config))
		return nullptr;
	return new DynamicsCardEditor(config);
}
}

REGISTER_FILTER_CARD_EDITOR(Compressor, createDynamicsCard)
REGISTER_FILTER_CARD_EDITOR(Limiter, createDynamicsCard)
