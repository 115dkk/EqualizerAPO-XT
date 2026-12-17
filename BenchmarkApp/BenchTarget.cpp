/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "BenchTarget.h"

#include <cmath>
#include <memory>
#include <vector>

#include <QDir>
#include <QFileInfo>

#include <objbase.h>

#include "asio/StreamFacts.h"
#include "audio/ChannelLayout.h"
#include "devices/DeviceAPOInfo.h"
#include "runtime/errors/WideError.h"
#include "services/audio/AudioFormatProbe.h"
#include "services/logging/Logging.h"
#include "services/registry/IRegistry.h"
#include "services/registry/RegistryPaths.h"
#include "services/registry/RegistrySettings.h"
#include "version.h"

namespace
{
QString bare(const QString& guid)
{
	QString text = guid.trimmed().toLower();
	text.remove(QLatin1Char('{'));
	text.remove(QLatin1Char('}'));
	return text;
}

// The default device and an endpoint's period come from COM. The platform
// plug-in has usually initialized it on this thread; the offscreen one has
// not.
class ComScope
{
public:
	ComScope() : owned(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {}
	~ComScope()
	{
		if (owned)
			CoUninitialize();
	}
	ComScope(const ComScope&) = delete;
	ComScope& operator=(const ComScope&) = delete;

private:
	bool owned;
};

QString installedConfigPath()
{
	try
	{
		IRegistry& registry = systemRegistry();
		if (registry.valueExists(APP_REGPATH, configPathValueName))
		{
			const QString folder = QString::fromStdWString(registry.readValue(APP_REGPATH, configPathValueName));
			if (!folder.isEmpty())
				return QDir::toNativeSeparators(QDir(folder).filePath(QStringLiteral("config.txt")));
		}
	}
	catch (const WideError& error)
	{
		LogFStatic(L"Benchmark: could not read the installed configuration path: %s", error.getMessage().c_str());
	}
	return QString();
}

QString kindName(AbstractAPOInfo::Kind kind)
{
	if (kind == AbstractAPOInfo::Kind::Asio)
		return QStringLiteral("asio");
	if (kind == AbstractAPOInfo::Kind::Endpoint)
		return QStringLiteral("endpoint");
	return QStringLiteral("voicemeeter");
}

std::vector<std::shared_ptr<AbstractAPOInfo>> allDevices()
{
	std::vector<std::shared_ptr<AbstractAPOInfo>> all;
	for (bool input : { false, true })
	{
		try
		{
			const auto infos = DeviceAPOInfo::loadAllInfos(input);
			all.insert(all.end(), infos.begin(), infos.end());
		}
		catch (const WideError&)
		{
		}
	}
	return all;
}

std::shared_ptr<AbstractAPOInfo> findDevice(const QString& deviceGuid, bool capture)
{
	const auto all = allDevices();
	if (!deviceGuid.isEmpty())
	{
		const QString wanted = bare(deviceGuid);
		for (const auto& info : all)
		{
			if (info->isInput() == capture && bare(QString::fromStdWString(info->getDeviceGuid())) == wanted)
				return info;
		}
		return nullptr;
	}

	// Started alone: the device Windows plays on.
	for (const auto& info : all)
	{
		if (!info->isInput() && info->kind() == AbstractAPOInfo::Kind::Endpoint && info->isDefaultDevice())
			return info;
	}
	return nullptr;
}
}

QVector<BenchDeviceEntry> BenchTarget::devices()
{
	const ComScope com;
	QVector<BenchDeviceEntry> entries;
	for (const auto& info : allDevices())
	{
		if (info->getDeviceGuid().empty())
			continue;
		entries.append(BenchDeviceEntry{ QString::fromStdWString(info->getDeviceGuid()),
			QString::fromStdWString(info->getDeviceName()), QString::fromStdWString(info->getConnectionName()),
			kindName(info->kind()), info->isInput(), info->isDefaultDevice(), info->isInstalled() });
	}
	return entries;
}

BenchTarget BenchTarget::standIn(const QString& configPath, unsigned sampleRate, unsigned channels, unsigned frames)
{
	BenchTarget target;
	target.configPath = configPath.isEmpty() ? installedConfigPath() : QDir::toNativeSeparators(QFileInfo(configPath).absoluteFilePath());
	target.configName = QFileInfo(target.configPath).fileName();
	target.setup.customPath = target.configPath.toStdWString();
	target.deviceFound = true;
	target.deviceKind = QStringLiteral("stand-in");
	target.setup.sampleRate = static_cast<float>(sampleRate);
	target.setup.inputChannelCount = channels;
	target.setup.realChannelCount = channels;
	target.setup.outputChannelCount = channels;
	target.setup.channelMask = static_cast<unsigned long>(ChannelLayout::getDefaultChannelMask(static_cast<int>(channels)));
	target.setup.deviceName = L"Stand-in device";
	target.setup.connectionName = L"Check";
	target.setup.manageProcessorMinimum = false;
	target.setup.efficiencyCoreProcessing = false;
	target.deviceBufferFrames = frames;
	return target;
}

BenchTarget BenchTarget::resolve(const QString& configPath, const QString& deviceGuid, bool capture)
{
	const ComScope com;
	BenchTarget target;
	target.configPath = configPath.isEmpty() ? installedConfigPath() : QDir::toNativeSeparators(QFileInfo(configPath).absoluteFilePath());
	target.configName = QFileInfo(target.configPath).fileName();
	target.setup.customPath = target.configPath.toStdWString();

	const std::shared_ptr<AbstractAPOInfo> device = findDevice(deviceGuid, capture);
	if (device == nullptr)
		return target;
	target.deviceFound = true;

	unsigned sampleRate = device->getSampleRate();
	if (sampleRate == 0)
		sampleRate = 48000;
	unsigned channels = device->getChannelCount();
	if (channels == 0)
		channels = 2;
	unsigned long mask = device->getChannelMask();
	if (mask == 0)
		mask = static_cast<unsigned long>(ChannelLayout::getDefaultChannelMask(static_cast<int>(channels)));

	target.setup.sampleRate = static_cast<float>(sampleRate);
	target.setup.inputChannelCount = channels;
	target.setup.realChannelCount = channels;
	target.setup.outputChannelCount = channels;
	target.setup.channelMask = mask;
	target.setup.capture = device->isInput();
	target.setup.deviceName = device->getDeviceName();
	target.setup.connectionName = device->getConnectionName();
	target.setup.deviceGuid = device->getDeviceGuid();
	// The options the playing hosts read: the wake-up cost of a core is part
	// of what real playback pays, so the measurement runs under the same.
	// Checks set EAPO_XT_TEST_NO_CPU_OPTIONS, as the test executables do, to
	// leave the machine's power plan alone.
	const bool cpuOptions = !engineoptions::cpuOptionsDisabledForTests();
	target.setup.manageProcessorMinimum = cpuOptions && readManageProcessorMinimum(systemRegistry());
	target.setup.efficiencyCoreProcessing = cpuOptions && readEfficiencyCoreProcessing(systemRegistry());
	target.fallbackBufferFrames = static_cast<unsigned>(std::lround(sampleRate * 0.01));

	target.deviceKind = kindName(device->kind());
	switch (device->kind())
	{
	case AbstractAPOInfo::Kind::Asio:
	{
		target.asio = true;
		try
		{
			eapo::asio::StreamShape shape;
			if (eapo::asio::StreamFacts::read(systemRegistry(), device->getDeviceGuid(), shape))
				target.deviceBufferFrames = shape.frames;
		}
		catch (const WideError&)
		{
		}
		break;
	}
	case AbstractAPOInfo::Kind::Endpoint:
	{
		// Dither: auto reads the depth the endpoint receives, as the APO does.
		// An ASIO entry's depth is known only to the wrapper while a stream
		// runs, so a Dither: auto line is not measured there.
		if (const auto* endpoint = dynamic_cast<const DeviceAPOInfo*>(device.get()); endpoint != nullptr && !device->isInput())
		{
			target.setup.outputPcmBits = endpoint->getOutputPcmBits();
			target.setup.sharedModeEndpoint = true;
			// A Send line sends into a ring only this process knows, so it
			// is measured (its cost here, its compensation delay) and the
			// sweep never reaches the device that is playing.
			target.setup.sendNamePrefix = L"Local\\EAPO.Benchmark." + std::to_wstring(GetCurrentProcessId()) + L".Send.";
		}
		// Which stage the lines run in. With the post-mix stage installed the
		// measurement is that stage's, as before. An endpoint with only the
		// pre-mix stage runs every line there, Stage: pre-mix ones included.
		// With both installed, the lines under Stage: pre-mix run in a second
		// engine that this measurement does not include.
		if (auto* endpoint = dynamic_cast<DeviceAPOInfo*>(device.get()); endpoint != nullptr && !device->isInput())
		{
			const DeviceAPOInfo::InstallState& installed = endpoint->getCurrentInstallState();
			if (installed.installPreMix && !installed.installPostMix)
			{
				target.setup.preMix = true;
				target.setup.postMixInstalled = false;
			}
		}
		const AudioFormatProbe::Result probe = AudioFormatProbe::probe(device->getDeviceGuid(), device->isInput());
		if (probe.defaultPeriodMs > 0.0)
			target.deviceBufferFrames = static_cast<unsigned>(std::lround(probe.defaultPeriodMs * sampleRate / 1000.0));
		break;
	}
	default:
		break;
	}
	return target;
}

eapo::bench::SessionRequest BenchTarget::sessionRequest(unsigned frames, double seconds) const
{
	eapo::bench::SessionRequest request;
	request.setup = setup;
	request.bufferFrames = frames;
	request.seconds = seconds;
	return request;
}

eapo::bench::ImpulseRequest BenchTarget::impulseRequest(unsigned frames, double maxSeconds) const
{
	eapo::bench::ImpulseRequest request;
	request.setup = setup;
	request.bufferFrames = frames;
	request.maxSeconds = maxSeconds;
	return request;
}

eapo::bench::RecordSubject BenchTarget::recordSubject(unsigned frames, double seconds, const QString& measuredAtUtc) const
{
	eapo::bench::RecordSubject record;
	record.configPath = configPath.toStdWString();
	record.deviceName = setup.deviceName;
	record.connectionName = setup.connectionName;
	record.deviceGuid = setup.deviceGuid;
	record.deviceKind = deviceKind.toStdWString();
	record.sampleRate = unsigned(setup.sampleRate);
	record.channels = setup.outputChannelCount;
	record.bufferFrames = frames;
	record.seconds = seconds;
	record.productVersion = eapoDisplayVersionW();
	record.measuredAtUtc = measuredAtUtc.toStdWString();
	return record;
}
