/*
	This file is part of EqualizerAPO, a system-wide equalizer.
	Copyright (C) 2024  Jonas Thedering

	This program is free software; you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation; either version 2 of the License, or
	(at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License along
	with this program; if not, write to the Free Software Foundation, Inc.,
	51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include "stdafx.h"
#include <services/registry/WindowsRegistry.h>
#include <services/windows/WindowsService.h>
#include <services/windows/AudioServiceNames.h>
#include <devices/DeviceTestWire.h>
#include <services/logging/Logging.h>
#include <platform/windows/ComPtr.h>
#include <ObjBase.h>
#include "DeviceTestThread.h"

namespace
{
ItemStatusType itemStatusType(DeviceTestItemStatus status)
{
	switch (status)
	{
	case DeviceTestItemStatus::Waiting: return ItemStatusType::waiting;
	case DeviceTestItemStatus::Success: return ItemStatusType::success;
	case DeviceTestItemStatus::Warning: return ItemStatusType::warning;
	case DeviceTestItemStatus::Error: break;
	}
	return ItemStatusType::error;
}

class TestDevice : public devicetest::Device
{
public:
	explicit TestDevice(std::shared_ptr<DeviceAPOInfo> info) : info(std::move(info)) {}
	std::wstring guid() const override { return info->getDeviceGuid(); }
	std::wstring deviceName() const override { return info->getDeviceName(); }
	std::wstring connectionName() const override { return info->getConnectionName(); }
	DeviceTestSelection selection() const override { return deviceTestSelectionOf(*info); }
	void ask() override { info->testAPOInstallation(); }
	void setMode(DeviceTestMode mode) override { info->getSelectedInstallState().installMode = static_cast<DeviceAPOInfo::InstallMode>(mode); }
	bool hasOriginal(DeviceTestStage stage) const override
	{
		return !(stage == DeviceTestStage::PreMix ? info->getOriginalAPOPreMix() : info->getOriginalAPOPostMix()).empty();
	}
	void reinstall(bool pre, bool post) override
	{
		auto& state = info->getSelectedInstallState();
		state.useOriginalAPOPreMix = pre;
		state.useOriginalAPOPostMix = post;
		info->reinstall();
	}
private:
	std::shared_ptr<DeviceAPOInfo> info;
};

class TestService : public devicetest::AudioService
{
	void restart() override { WindowsServiceControl::restart(audioServiceName); }
};

class TestChannel : public devicetest::Channel
{
public:
	explicit TestChannel(const std::wstring& name) : receiver(name) {}
	unsigned failedClients() const override { return receiver.failedClients(); }
	devicetest::ChannelItem waitUntil(std::chrono::steady_clock::time_point timeout) override
	{
		devicetest::ChannelItem item;
		const std::string message = receiver.waitUntil(timeout);
		if (message.empty())
			return item;
		QJsonParseError error;
		QJsonDocument jsonDoc = QJsonDocument::fromJson(QByteArray(QString::fromStdString(message).toUtf8()), &error);
		if (jsonDoc.isNull())
		{
			item.kind = devicetest::ChannelItem::Kind::Unreadable;
			item.detail = error.errorString().toStdWString();
			return item;
		}
		QJsonObject jsonObj = jsonDoc.object();
		item.kind = devicetest::ChannelItem::Kind::Message;
		item.guid = jsonObj.value(QLatin1String(devicetest::wire::kKeyDeviceGuid)).toString().toStdWString();
		item.stage = deviceTestStageFromWire(jsonObj.value(QLatin1String(devicetest::wire::kKeyStage)).toString().toStdString());
		item.phase = deviceTestPhaseFromWire(jsonObj.value(QLatin1String(devicetest::wire::kKeyPhase)).toString().toStdString());
		return item;
	}
private:
	ReceiveThread receiver;
};

class TestChannels : public devicetest::ChannelFactory
{
	std::unique_ptr<devicetest::Channel> open(const std::wstring& name) override { return std::make_unique<TestChannel>(name); }
};
}

DeviceTestThread::DeviceTestThread(QObject* parent, const QVector<std::shared_ptr<DeviceAPOInfo>>& devices)
	: QThread(parent)
{
	qRegisterMetaType<ItemStatusType>();
	qRegisterMetaType<DeviceTestOutcome>();
	qRegisterMetaType<DeviceTestStop>();
	QHash<QString, std::shared_ptr<DeviceAPOInfo>> byGuid;
	for (const auto& info : devices)
		if (!info->isDisabled() && !info->isUnplugged())
			byGuid.insert(QString::fromStdWString(info->getDeviceGuid()).toLower(), info);
	for (const auto& info : byGuid)
		this->devices.append(info);
}

void DeviceTestThread::showStatus(const QString& deviceGuid, DeviceTestStage stage, DeviceTestItemStatus status)
{
	emit setItemStatus(deviceGuid, stage == DeviceTestStage::PostMix, itemStatusType(status));
}

std::uint64_t DeviceTestThread::utcFileTime() const
{
	FILETIME now;
	GetSystemTimeAsFileTime(&now);
	return (std::uint64_t(now.dwHighDateTime) << 32) | now.dwLowDateTime;
}

void DeviceTestThread::run()
{
	SCOPE_EXIT{emit finished(); };

	winutil::ComApartment apartment(COINIT_MULTITHREADED);
	if (!apartment.isUsable())
	{
		emit logError(tr("Could not initialize COM for device testing."));
		emit runStopped(DeviceTestStop::ComUnavailable, tr("COM initialization failed (0x%1).")
			.arg(static_cast<qulonglong>(apartment.status()), 8, 16, QLatin1Char('0')));
		emit abort(tr("COM initialization failed (0x%1).")
			.arg(static_cast<qulonglong>(apartment.status()), 8, 16, QLatin1Char('0')), -1);
		return;
	}

	TestService service;
	TestChannels channels;
	std::vector<std::unique_ptr<TestDevice>> adapters;
	std::vector<devicetest::Device*> endpoints;
	for (const auto& info : devices)
	{
		adapters.push_back(std::make_unique<TestDevice>(info));
		endpoints.push_back(adapters.back().get());
	}
	devicetest::Run run(systemRegistry(), service, channels, endpoints, *this, *this, &activity);
	run.execute();
}

void DeviceTestThread::onEvent(const devicetest::Event& event)
{
	using Kind = devicetest::Event::Kind;
	using Site = devicetest::Event::FailureSite;
	const QString guid = QString::fromStdWString(event.guid);
	const QString detail = QString::fromStdWString(event.detail);
	switch (event.kind)
	{
	case Kind::Restarting:
		emit log(tr("Restarting audio service..."));
		break;
	case Kind::Checking:
		emit log(tr("Checking APO installation..."));
		break;
	case Kind::Row:
		showStatus(guid, event.stage, event.status);
		break;
	case Kind::Unreachable:
		emit deviceUnreachable(guid, detail);
		emit showErrorDialog(detail);
		break;
	case Kind::UnknownGuid:
		emit logError(tr("Received unknown device GUID %1.").arg(guid));
		break;
	case Kind::CheckFailed:
		emit logError(tr("Check failed for %n device(s).", nullptr, event.count));
		break;
	case Kind::GaveUp:
		emit deviceGaveUp(guid, event.outcome, QString::fromLatin1(deviceTestModeName(event.mode)));
		break;
	case Kind::SettingMode:
		emit log(tr("Setting install mode for %1 %2 to %3.").arg(QString::fromStdWString(event.deviceName))
			.arg(QString::fromStdWString(event.connectionName)).arg(QString::fromLatin1(deviceTestModeName(event.mode))));
		break;
	case Kind::Refused:
		emit logError(detail);
		emit deviceRefused(guid, detail);
		break;
	case Kind::TryingOtherConfigurations:
		emit log(tr("Trying other configurations..."));
		break;
	case Kind::Unreadable:
		emit logError(detail);
		break;
	case Kind::ClientFailures:
		// A client that connected and sent nothing whole. Its device shows as
		// unanswered in this round, which the window already says; the count goes
		// to the log file, not to the window, whose sentences are the reviewed ones.
		LogFStatic(L"Device test: ignored %d incomplete response(s) on the pipe", event.count);
		break;
	case Kind::CleanupFailed:
		emit logError(tr("Could not remove the device test registration: %1").arg(detail));
		break;
	case Kind::Stopped:
		if (event.site == Site::StartupCleanup)
			emit logError(tr("Could not remove the device test registration: %1").arg(detail));
		else if (event.site == Site::Publication)
			emit logError(tr("Could not prepare the device test."));
		else if (event.site == Site::Service)
			emit logError(tr("Restart failed."));
		else if (event.site == Site::Parse)
			emit logError(detail);
		emit runStopped(event.reason, detail);
		if (event.site == Site::Service || event.site == Site::Publication)
			emit abort(detail, -1);
		else if (event.site == Site::Channel)
			emit showErrorDialog(detail);
		break;
	case Kind::Done:
		nonWorking.store(event.count);
		verdictValue.store(event.verdict);
		if (event.count == 0)
			emit log("<b>" + tr("Checks done. No problems were detected.") + "</b>");
		else
			emit logError("<b>" + tr("Checks done. Problems were detected for %n device(s).", nullptr, event.count) + "</b>");
		break;
	}
}
