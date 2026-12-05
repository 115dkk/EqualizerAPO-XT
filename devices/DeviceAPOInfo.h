/*
	This file is part of EqualizerAPO, a system-wide equalizer.
	Copyright (C) 2012  Jonas Thedering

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

#pragma once

#include <functional>
#include <string>
#include <vector>
#include <memory>
#include "AbstractAPOInfo.h"
#include "DeviceException.h"
#include "EndpointProbe.h"
#include "asio/EntryOptions.h"
#include "services/registry/IRegistry.h"
#include "services/registry/RegistryTransaction.h"

#define APOGUID_NULL L"{00000000-0000-0000-0000-000000000000}"
#define APOGUID_NOKEY L"!KEY"
#define APOGUID_NOVALUE L"!VALUE"

class DeviceAPOInfo : public AbstractAPOInfo
{
public:
	enum InstallMode
	{
		INSTALL_LFX_GFX = 0,
		INSTALL_SFX_MFX = 1,
		INSTALL_SFX_EFX = 2
	};

	struct InstallState
	{
		bool installPreMix;
		bool installPostMix;
		bool useOriginalAPOPreMix;
		bool useOriginalAPOPostMix;
		bool autoAdjust;
		InstallMode installMode;
		bool allowSilentBufferModification;
		// The Device Selector's "Send" option: this playback endpoint plays audio
		// that Send: lines on other endpoints hand to it. Stored as
		// ReceiveFromEndpoints; while it is on, silent-buffer modification is
		// written as on and the resident EqualizerAPOHost keeps a stream open on
		// the endpoint from logon. Offered only to render endpoints with the
		// post-mix stage. The headless install sets it with --receive.
		bool receiveFromEndpoints;
		// ResampleReceived: apply fractional rate conversion and clock-drift
		// correction to Send audio received by this playback endpoint. It remains
		// stored while receiving is off and has no effect until receiving resumes.
		bool resampleReceived;
		// "Use in ASIO apps": an entry for this endpoint in the ASIO driver
		// list, served by the wrapper over a WASAPI exclusive target
		// (asio/WasapiExclusiveTarget.h), for applications whose
		// exclusive-mode stream no APO can reach. Part of the installation:
		// it goes with the APO and leaves with it. The headless install sets it
		// with --asio-entry (--exclusive-mode-eq, its first name, is still
		// accepted).
		bool asioEntry;
		// The entry's stream options, the same ones an ASIO driver row offers
		// (AsioAPOInfo). Only written while asioEntry is on.
		eapo::asio::EntryOptions asioEntryOptions;
		// The recording endpoint GUID ({...}) whose channels this playback
		// endpoint's ASIO entry offers as its inputs (#575), empty for none.
		// Only for playback endpoints; the inputs reach the application
		// unprocessed. Stored as the record's CaptureEndpoint. The headless
		// install sets it with --asio-inputs.
		std::wstring asioInputsFrom;

		InstallState()
		{
			installPreMix = false;
			installPostMix = false;
			useOriginalAPOPreMix = false;
			useOriginalAPOPostMix = false;
			autoAdjust = true;
			installMode = INSTALL_LFX_GFX;
			allowSilentBufferModification = false;
			receiveFromEndpoints = false;
			resampleReceived = false;
			asioEntry = false;
		}

		bool operator==(const InstallState&) const = default;
	};

	// Every registry access this class makes goes through the injected port. The
	// default is the live adapter, so the existing callers (DeviceSelector,
	// Editor, ApoRegistration, the APO DLL) keep compiling unchanged and keep
	// talking to the real HKLM; a test hands in an in-memory fake instead.
	explicit DeviceAPOInfo(IRegistry& registry = systemRegistry(), const EndpointProbe& probe = systemEndpointProbe());

	static std::vector<std::shared_ptr<AbstractAPOInfo>> loadAllInfos(bool input, IRegistry& registry = systemRegistry());
	bool load(const std::wstring& deviceGuid, std::wstring defaultDeviceGuid = L"");
	// load() without the default-endpoint lookup, which goes through the
	// MMDevice enumerator: everything it reads comes through the registry
	// port. isDefaultDevice() stays false. The APO reads its endpoint this way
	// from inside audiodg (ApoRuntimeFacts.h).
	bool loadFromRegistry(const std::wstring& deviceGuid);
	Kind kind() const override {return Kind::Endpoint;}
	bool canBeUpgraded() const override;
	bool hasChanges() const override;
	// True when the audio driver published an effect chain (an FxProperties
	// key) of its own. Installing on a device without one creates the key,
	// which is the common case for microphones and virtual cables. The
	// install report and the tests read it; the Device Selector used to label
	// such devices "experimental" and no longer does - the path is the same
	// one the capture gate in CI exercises.
	bool hasDriverEffectChain() const;
	std::wstring getOriginalAPOPreMix();
	std::wstring getOriginalAPOPostMix();
	bool changesNeedAudioRestart() const override
	{
		return true;
	}
	// Whether the ASIO entry can be offered to 32-bit hosts: the x86
	// wrapper ships beside the product (not in ARM64 builds).
	bool canHostAsio32() const;

	// POST-CONDITIONS ON FAILURE. All three run their registry changes inside one
	// RegistryTransaction, so a throw leaves the endpoint as it was found: no
	// half-connected device, and in particular no state that load() would go on
	// to report as installed. The exception that comes out is the original one,
	// not a rollback failure.
	//
	// Two caveats, both from RegistryTransaction and both harmless here. If
	// install() had to take ownership of a driver-owned FxProperties key, the
	// widened permissions stay after a rollback, because a security descriptor is
	// not something this port can store and put back. And the .reg backup of the
	// driver's APO GUIDs stays on disk, because it is the artefact the user is
	// told to keep.
	//
	// If a rollback step itself fails - some other process deleted the key we
	// were putting a value back into - the step is recorded rather than thrown,
	// and the original exception still comes out. Nothing carries those records
	// out to the caller yet; they are the reason the transaction keeps them.
	void install() override;
	void uninstall() override;
	// Was uninstall(); load(); install(), which left the device uninstalled when
	// the middle call threw. The three now share one transaction, so the endpoint
	// either ends up reinstalled or untouched.
	void reinstall() override;
	std::wstring getConnectionName() const override;
	std::wstring getDeviceName() const override;
	std::wstring getDeviceGuid() const override;
	std::wstring getDeviceString() const override;
	unsigned getChannelCount() const override;
	unsigned getSampleRate() const override;
	unsigned getOutputPcmBits() const;
	unsigned long getChannelMask() const override;
	bool isInput() const override;
	bool isInstalled() const override;
	bool isEnhancementsDisabled() const override;
	bool isDefaultDevice() const override;
	bool isDisabled() const override;
	bool isUnplugged() const override;
	bool receivesFromEndpoints() const override
	{
		return currentInstallState.receiveFromEndpoints;
	}
	const InstallState& getCurrentInstallState();
	InstallState& getSelectedInstallState();
	// By const reference: both callers copy into a local or compare, and the
	// strings live as long as the info object. cppcheck only started asking for
	// this once the header moved beside its base and the class became fully
	// visible to the analysis.
	const std::wstring& getPreMixChildGuid() const;
	const std::wstring& getPostMixChildGuid() const;
	void testAPOInstallation();

private:
	// The bodies of install() and uninstall(), performing every registry change
	// through the transaction they are given rather than through the member port.
	// reinstall() calls both inside one transaction, which is the only reason they
	// are split out.
	void installWithin(RegistryTransaction& plan);
	void uninstallWithin(RegistryTransaction& plan);
	// The ASIO entry: applyAsioEntry writes the wrapper record and the
	// registration when the selection asks for one; removeAsioEntry takes
	// both away. Both run inside the
	// operation's transaction.
	void applyAsioEntry(RegistryTransaction& plan);
	void removeAsioEntry(RegistryTransaction& plan);

	// The one place the three public operations share: it records what the
	// device looked like beforehand and runs the steps through
	// ReportedOperation::run (one transaction, the report filled whether they
	// finished or threw). The steps are a callable because reinstall() is three
	// of them under one transaction, which a member-function pointer could not
	// express.
	void runReported(DeviceInstallReport::Operation operation,
		const std::function<void(RegistryTransaction&)>& steps);
	void beginReport(DeviceInstallReport::Operation operation);

	bool readEndpointIdentity(const std::wstring& deviceGuid, std::wstring& keyPath);
	void readEndpointFormat(const std::wstring& keyPath);
	void readEnhancementState(const std::wstring& keyPath);
	void resetInstallState();
	void readOriginalApoGuids(const std::wstring& fxPropertiesPath);
	bool findInstalledEffectSlots(const std::wstring& fxPropertiesPath, bool* foundAt);
	void readChildApoState(const std::wstring& deviceGuid, const bool* foundAt);
	void chooseUninstalledInstallMode(const std::wstring& keyPath);
	void readEffectState(const std::wstring& keyPath, const std::wstring& deviceGuid);
	void readAsioEntry(const std::wstring& deviceGuid);

	std::wstring deviceName;
	std::wstring connectionName;
	std::wstring deviceGuid;
	unsigned channelCount = 0;
	unsigned sampleRate = 0;
	unsigned outputPcmBits = 0;
	unsigned long channelMask = 0;
	bool defaultDevice = false;
	bool enhancementsDisabled = false;
	bool disabled = false;
	bool unplugged = false;

	// used for creating child APO
	std::wstring preMixChildGuid;
	std::wstring postMixChildGuid;

	// used for uninstallation
	std::wstring originalApoGuids[5];

	bool input = false;
	bool installed = false;
	// The endpoint's ASIO entry is registered under a name that is not
	// printable ASCII, as versions up to v2.97.0 wrote it (#575): an upgrade
	// writes it again under its ASCII name.
	bool asioEntryNameStale = false;
	std::wstring version;
	InstallState currentInstallState;
	// selection in GUI
	InstallState selectedInstallState;

	// A reference, not a value: the adapter is a process-wide singleton and the
	// fake outlives the info object in a test, so there is nothing to own here.
	// It also makes the class non-assignable, which is harmless - every
	// DeviceAPOInfo in the tree is constructed in place and used through a
	// shared_ptr or as a local.
	IRegistry& registry;
	const EndpointProbe& probe;
};


