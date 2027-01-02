/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "../TestHarness.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

#include "filters/VSTPluginCommand.h"
#include "text/WideString.h"
#include "vst/winehost/GuestPath.h"
#include "vst/winehost/HostEditClient.h"
#include "vst/winehost/Runtime.h"

namespace allocation_gate
{
void failNextOfSize(size_t size) noexcept;
}

namespace
{
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using eapo::vst::editwire::ReplyStatus;
using eapo::vst::winehost::HostEditClient;
using eapo::vst::winehost::HostEditError;
using eapo::vst::winehost::HostEditTransportError;
using eapo::vst::winehost::Locations;

class EnvironmentValue
{
public:
	EnvironmentValue(const char* key, const char* value) : name(key)
	{
		if (const char* old = std::getenv(key))
		{
			previous = old;
			wasPresent = true;
		}
		if ((value == nullptr ? unsetenv(key) : setenv(key, value, 1)) != 0)
			throw std::runtime_error("cannot set edit test environment");
	}

	~EnvironmentValue()
	{
		if (wasPresent)
			setenv(name.c_str(), previous.c_str(), 1);
		else
			unsetenv(name.c_str());
	}

	EnvironmentValue(const EnvironmentValue&) = delete;
	EnvironmentValue& operator=(const EnvironmentValue&) = delete;

private:
	std::string name;
	std::string previous;
	bool wasPresent = false;
};

class EditFixture
{
public:
	EditFixture()
	{
		std::string pattern = (fs::temp_directory_path() / "eapo-edit-client-test-XXXXXX").string();
		char* made = mkdtemp(pattern.data());
		if (made == nullptr)
			throw std::runtime_error("cannot create edit client test directory");
		root = made;
		native = root / "native";
		payload = root / "payload";
		drive = payload / "wine-prefix/drive_c";
		plugin = drive / "plugins/test.dll";
		fs::create_directories(native);
		fs::create_directories(payload / "wine-prefix/dosdevices");
		fs::create_directories(drive / "app");
		fs::create_directories(drive / "plugins");
		fs::create_directories(drive / "config");
		fs::create_directories(payload / "home");
		fs::create_directories(payload / "tmp");
		fs::create_directories(payload / "runtime-win/files/share/wine/nls");
		fs::create_symlink("../drive_c", payload / "wine-prefix/dosdevices/c:");
		fs::copy_file(EAPO_WINEHOST_TEST_SERVER, native / "libvst_wineserver.so");
		fs::copy_file(EAPO_WINEHOST_TEST_LAUNCHER, native / "libvst_wine.so");
		fs::permissions(native / "libvst_wineserver.so", fs::perms::owner_all);
		fs::permissions(native / "libvst_wine.so", fs::perms::owner_all);
		writeFile(drive / "app/H.exe", "MZ host stand-in\n");
		writeFile(drive / "relay2.exe", "MZ relay stand-in\n");
		writeFile(plugin, "MZ edit test plug-in\n");
		writeControl();
		nativeEnvironment = std::make_unique<EnvironmentValue>(
			"EAPO_XT_WINE_HOST_NATIVE", native.c_str());
		payloadEnvironment = std::make_unique<EnvironmentValue>(
			"EAPO_XT_WINE_HOST_PAYLOAD", payload.c_str());
	}

	~EditFixture()
	{
		payloadEnvironment.reset();
		nativeEnvironment.reset();
		std::error_code error;
		fs::remove_all(root, error);
	}

	EditFixture(const EditFixture&) = delete;
	EditFixture& operator=(const EditFixture&) = delete;

	static Locations locations()
	{
		return Locations::read();
	}

	// panel: the PanelMode of StandInLauncher.c.
	void writeControl(uint32_t openStatus = 0, uint32_t stallKind = 0, uint32_t exitKind = 0,
		uint32_t panel = 0) const
	{
		std::ofstream file(payload / "tmp/winehost-control", std::ios::trunc);
		file << "edit_open_status=" << openStatus << '\n'
			<< "edit_stall_kind=" << stallKind << '\n'
			<< "edit_exit_kind=" << exitKind << '\n'
			<< "edit_panel=" << panel << '\n';
		if (!file)
			throw std::runtime_error("cannot write edit test control");
	}

	std::u16string capturedOpenText() const
	{
		std::ifstream file(payload / "tmp/edit-open-payload.bin", std::ios::binary);
		const std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		if (!file || (bytes.size() & 1u) != 0)
			throw std::runtime_error("cannot read captured edit Open text");
		std::u16string result;
		result.reserve(bytes.size() / 2);
		for (size_t index = 0; index < bytes.size(); index += 2)
		{
			result.push_back(static_cast<char16_t>(static_cast<unsigned char>(bytes[index]))
				| static_cast<char16_t>(static_cast<unsigned char>(bytes[index + 1]) << 8));
		}
		return result;
	}

	bool hasEditRelayLog() const
	{
		for (const auto& entry : fs::directory_iterator(payload / "tmp"))
		{
			const std::string name = entry.path().filename().string();
			if (name.starts_with("winehost-edit-") && name.ends_with(".relay.log"))
				return true;
		}
		return false;
	}

	static void writeFile(const fs::path& path, const std::string& contents)
	{
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
		if (!file)
			throw std::runtime_error("cannot write edit fixture file");
	}

	fs::path root;
	fs::path native;
	fs::path payload;
	fs::path drive;
	fs::path plugin;

private:
	std::unique_ptr<EnvironmentValue> nativeEnvironment;
	std::unique_ptr<EnvironmentValue> payloadEnvironment;
};

bool throwsPathError(const Locations& locations, const fs::path& path, const std::string& expected)
{
	try
	{
		(void)eapo::vst::winehost::guestLibraryPath(locations, path.wstring());
	}
	catch (const std::runtime_error& error)
	{
		return error.what() == expected;
	}
	return false;
}
}

namespace
{
std::wstring fromWire(const std::u16string& text)
{
	std::string bytes;
	for (const char16_t unit : text)
	{
		bytes.push_back(static_cast<char>(unit & 0xff));
		bytes.push_back(static_cast<char>(unit >> 8));
	}
	return text::fromUtf16Le(bytes);
}
}

TEST_CASE(WineHostTests, editClientFullSession)
{
	EditFixture fixture;
	const std::wstring body = L" Gain 0.25";
	{
		HostEditClient client(fixture.locations());
		const std::u16string name = client.open(fixture.plugin.wstring(), body, 48000.0, 2);
		harness.expect(name == u"Stand-in plug-in", "edit Open returns the stand-in plug-in name");
		const std::u16string openText = fixture.capturedOpenText();
		harness.expect(openText == u"Library \"C:\\plugins\\test.dll\" Gain 0.25",
			"edit Open carries the guest library token and serialized body");
		// The host parses this text with the same grammar, so it has to be a valid command.
		const VSTPluginCommand parsed = VSTPluginCommand::parse(fromWire(openText));
		harness.expect(parsed.valid && parsed.libraryPath == L"C:\\plugins\\test.dll",
			"the Open text is a command the host accepts");

		bool secondOpenRefused = false;
		try
		{
			(void)client.open(fixture.plugin.wstring(), body, 48000.0, 2);
		}
		catch (const HostEditError& error)
		{
			secondOpenRefused = error.status == ReplyStatus::BadRequest;
		}
		harness.expect(secondOpenRefused, "a second Open is refused locally");

		const auto parameters = client.list();
		harness.requireEqual(parameters.size(), size_t{2}, "List returns two stand-in parameters");
		harness.expect(parameters[0].id == 10 && parameters[0].flags == 1
			&& parameters[0].value == 0.25 && parameters[0].name == u"Gain"
			&& parameters[0].unit == u"dB" && parameters[0].display == u"-12 dB",
			"List returns the writable parameter");
		harness.expect(parameters[1].id == 11 && parameters[1].flags == 2
			&& parameters[1].value == 0.75 && parameters[1].name == u"Meter"
			&& parameters[1].unit.empty() && parameters[1].display == u"0.75",
			"List returns the read-only parameter");

		const auto changed = client.set(10, 0.625);
		harness.expect(changed.value == 0.625 && changed.display == u"updated",
			"Set returns the stand-in value and display text");
		bool readOnlyRefused = false;
		try
		{
			(void)client.set(11, 0.5);
		}
		catch (const HostEditError& error)
		{
			readOnlyRefused = error.status == ReplyStatus::BadRequest
				&& dynamic_cast<const HostEditTransportError*>(&error) == nullptr;
		}
		harness.expect(readOnlyRefused, "Set on the read-only parameter is refused");
		harness.expect(client.list()[0].value == 0.625, "the session stays usable and List shows the new value");
		harness.expect(client.read() == u" Gain 0.625",
			"Read returns the body with the value Set stored");
		client.close();
		harness.expectFalse(fixture.hasEditRelayLog(), "a clean edit Close removes its relay log");
	}
}

TEST_CASE(WineHostTests, editClientMapsOpenFailure)
{
	EditFixture fixture;
	fixture.writeControl(static_cast<uint32_t>(ReplyStatus::PluginFailed));
	HostEditClient client(fixture.locations());
	bool mapped = false;
	try
	{
		(void)client.open(fixture.plugin.wstring(), L"", 48000.0, 2);
	}
	catch (const HostEditError& error)
	{
		mapped = error.status == ReplyStatus::PluginFailed
			&& std::string(error.what()) == "stand-in Open failed"
			&& dynamic_cast<const HostEditTransportError*>(&error) == nullptr;
	}
	harness.expect(mapped, "Open failure status and UTF-16 message reach the caller");
	client.close();
}

TEST_CASE(WineHostTests, editClientTimesOutStalledReply)
{
	EditFixture fixture;
	fixture.writeControl(0, 3, 0);
	HostEditClient::Timeouts timeouts;
	timeouts.startupMs = 3000;
	timeouts.openMs = 3000;
	timeouts.callMs = 100;
	HostEditClient client(fixture.locations(), timeouts);
	(void)client.open(fixture.plugin.wstring(), L"", 48000.0, 2);
	const auto started = Clock::now();
	bool timedOut = false;
	try
	{
		(void)client.list();
	}
	catch (const HostEditTransportError& error)
	{
		timedOut = error.status == ReplyStatus::BadRequest
			&& std::string(error.what()).find("timeout") != std::string::npos;
	}
	const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started);
	harness.expect(timedOut, "a stalled edit reply becomes a transport timeout");
	harness.expect(elapsed < std::chrono::seconds(1), "the test timeout knob keeps the stall test under one second");
	harness.expect(fixture.hasEditRelayLog(), "a timed-out edit session keeps its relay log");
}

TEST_CASE(WineHostTests, failedReplyAllocationClosesTheSessionBeforeTheNextRequest)
{
	EditFixture fixture;
	HostEditClient client(fixture.locations());
	client.open(fixture.plugin.wstring(), L"", 48000.0, 2);
	bool failed = false;
	// StandInLauncher List: count, two records with three 16-bit lengths
	// each, and 21 UTF-16 code units. The empty List request is only 8 bytes.
	allocation_gate::failNextOfSize(90);
	try
	{
		(void)client.list();
	}
	catch (const std::bad_alloc&)
	{
		failed = true;
	}
	allocation_gate::failNextOfSize(0);
	harness.require(failed, "the announced List payload allocation failed");
	bool closed = false;
	try
	{
		(void)client.read();
	}
	catch (const HostEditError& error)
	{
		closed = dynamic_cast<const HostEditTransportError*>(&error) != nullptr
			&& std::string(error.what()) == "the Wine edit session is closed";
	}
	harness.expect(closed, "the next request sees a closed session, not the unread List payload");
}

TEST_CASE(WineHostTests, editClientClosesAfterRelayExit)
{
	EditFixture fixture;
	fixture.writeControl(0, 0, 3);
	HostEditClient::Timeouts timeouts;
	timeouts.startupMs = 3000;
	timeouts.openMs = 3000;
	timeouts.callMs = 500;
	HostEditClient client(fixture.locations(), timeouts);
	(void)client.open(fixture.plugin.wstring(), L"", 48000.0, 2);
	bool exitReported = false;
	try
	{
		(void)client.list();
	}
	catch (const HostEditTransportError& error)
	{
		exitReported = error.status == ReplyStatus::BadRequest;
	}
	harness.expect(exitReported, "an edit relay exit becomes a transport error");
	const auto started = Clock::now();
	bool stayedClosed = false;
	try
	{
		(void)client.read();
	}
	catch (const HostEditTransportError& error)
	{
		stayedClosed = error.status == ReplyStatus::BadRequest;
	}
	const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started);
	harness.expect(stayedClosed, "later calls fail after the relay has exited");
	harness.expect(elapsed < std::chrono::milliseconds(100), "a later call on the closed client fails at once");
	harness.expect(fixture.hasEditRelayLog(), "an exited edit session keeps its relay log");
}

TEST_CASE(WineHostTests, editClientCarriesAPanel)
{
	using namespace eapo::vst::editwire;
	EditFixture fixture;
	fixture.writeControl(0, 0, 0, 1);
	HostEditClient client(fixture.locations());
	(void)client.open(fixture.plugin.wstring(), L"", 48000.0, 2);
	const PanelSize size = client.panelOpen(1.5);
	harness.expect(size.width == 4 && size.height == 3, "PanelOpen returns the editor size");

	PanelExchangeRequest request;
	const PanelExchangeReply first = client.panelExchange(request);
	harness.expect(first.width == 4 && first.height == 3 && first.frame == 1 && first.edits == 0
		&& first.dirtyWidth == 4 && first.dirtyHeight == 3, "the first exchange carries the whole canvas");
	harness.requireEqual(first.pixels.size(), size_t{48}, "the canvas has 12 pixels");
	harness.expect(first.pixels[0] == 0 && first.pixels[3] == 255 && first.pixels[44] == 11
		&& first.pixels[47] == 255, "the pixels arrive in order");

	request.knownFrame = 1;
	const PanelExchangeReply same = client.panelExchange(request);
	harness.expect(same.frame == 1 && same.dirtyWidth == 0 && same.pixels.empty(),
		"a known canvas is not sent again");

	request.inputs = {{PanelInputType::PointerDown, 1, 2, 0}, {PanelInputType::PointerUp, 1, 2, 0}};
	const PanelExchangeReply clicked = client.panelExchange(request);
	harness.expect(clicked.frame == 2 && clicked.edits == 2 && clicked.dirtyWidth == 4,
		"both inputs reach the host");
	client.panelClose();

	bool closed = false;
	try
	{
		(void)client.panelExchange(request);
	}
	catch (const HostEditError& error)
	{
		closed = dynamic_cast<const HostEditTransportError*>(&error) == nullptr;
	}
	harness.expect(closed, "an exchange after PanelClose is refused by the host");
	harness.expectEqual(client.list().size(), size_t{2}, "the edit session outlives its panel");
	bool scaleRefused = false;
	try
	{
		(void)client.panelOpen(4.5);
	}
	catch (const HostEditError& error)
	{
		scaleRefused = error.status == ReplyStatus::BadRequest
			&& std::string(error.what()) == "the editor scale is out of range";
	}
	harness.expect(scaleRefused, "a scale over 4 is refused before it is sent");
}

TEST_CASE(WineHostTests, editClientReadsALargePictureThatArrivesInPieces)
{
	EditFixture fixture;
	fixture.writeControl(0, 0, 0, 2);
	HostEditClient client(fixture.locations());
	(void)client.open(fixture.plugin.wstring(), L"", 48000.0, 2);
	(void)client.panelOpen(1.0);
	const auto reply = client.panelExchange({});
	harness.expect(reply.width == 1024 && reply.height == 640, "the canvas size arrives");
	harness.requireEqual(reply.pixels.size(), size_t{2621440}, "2.5 MiB of pixels arrive");
	// The stand-in numbers the pixels: B, G and R are the low three bytes.
	size_t wrong = 0;
	for (size_t pixel = 0; pixel < 655360; ++pixel)
	{
		const size_t at = pixel * 4;
		if ((reply.pixels[at] | reply.pixels[at + 1] << 8 | reply.pixels[at + 2] << 16) != static_cast<int>(pixel)
			|| reply.pixels[at + 3] != 255)
			++wrong;
	}
	harness.expectEqual(wrong, size_t{0}, "no pixel is lost, repeated or shifted between pieces");
	harness.expectEqual(client.list().size(), size_t{2}, "the pipe is still in step after the picture");
}

TEST_CASE(WineHostTests, editClientRecognizesBusyEditorsAcrossHostVersions)
{
	for (const int mode : {4, 5})
	{
		EditFixture fixture;
		fixture.writeControl(0, 0, 0, mode);
		HostEditClient client(fixture.locations());
		(void)client.open(fixture.plugin.wstring(), L"", 48000.0, 2);
		bool busy = false;
		try
		{
			(void)client.panelOpen(1.0);
		}
		catch (const HostEditError& error)
		{
			busy = static_cast<uint32_t>(error.status) == 5
				&& (mode == 4 || std::string(error.what()) == "Busy");
		}
		harness.expect(busy, mode == 4 ? "the pinned host reports an editor conflict" : "the new host can change its text");
		harness.expectEqual(client.list().size(), size_t{2}, "the conflict leaves the session usable");
	}
}

TEST_CASE(WineHostTests, editClientKeepsTheSessionOfAHostWithoutPanels)
{
	EditFixture fixture;
	HostEditClient client(fixture.locations());
	(void)client.open(fixture.plugin.wstring(), L"", 48000.0, 2);
	bool refused = false;
	try
	{
		(void)client.panelOpen(1.0);
	}
	catch (const HostEditError& error)
	{
		refused = error.status == ReplyStatus::BadRequest
			&& dynamic_cast<const HostEditTransportError*>(&error) == nullptr;
	}
	harness.expect(refused, "an older host's BadRequest reaches the caller as the host's answer");
	harness.expectEqual(client.list().size(), size_t{2}, "List still works after the refusal");
}

TEST_CASE(WineHostTests, editClientEndsTheSessionOnAMalformedPicture)
{
	EditFixture fixture;
	fixture.writeControl(0, 0, 0, 3);
	HostEditClient client(fixture.locations());
	(void)client.open(fixture.plugin.wstring(), L"", 48000.0, 2);
	(void)client.panelOpen(1.0);
	bool malformed = false;
	try
	{
		(void)client.panelExchange({});
	}
	catch (const HostEditTransportError& error)
	{
		malformed = std::string(error.what()) == "Wine edit host returned a malformed PanelExchange reply";
	}
	harness.expect(malformed, "a dirty rectangle past the canvas is a transport error");
	bool closed = false;
	try
	{
		(void)client.list();
	}
	catch (const HostEditTransportError& error)
	{
		closed = std::string(error.what()) == "the Wine edit session is closed";
	}
	harness.expect(closed, "the session is over after a malformed reply");
}

TEST_CASE(WineHostTests, guestLibraryPathChecksContainmentAndToken)
{
	EditFixture fixture;
	const Locations locations = fixture.locations();
	harness.expectEqual(eapo::vst::winehost::guestLibraryPath(locations, fixture.plugin.wstring()),
		std::string("C:\\plugins\\test.dll"), "an in-drive library gets a Wine C path");

	const fs::path outsideDrive = fixture.payload / "outside-drive.dll";
	EditFixture::writeFile(outsideDrive, "MZ outside drive\n");
	harness.expect(throwsPathError(locations, outsideDrive, "library name is outside the Wine C drive"),
		"a library name outside drive C is refused");
	harness.expectFalse(fs::exists(fixture.payload / "tmp/host-starts"),
		"a refused library path does not start the shared runtime");

	const fs::path external = fixture.root / "external.dll";
	EditFixture::writeFile(external, "MZ external target\n");
	const fs::path link = fixture.drive / "plugins/outside-link.dll";
	fs::create_symlink(external, link);
	harness.expect(throwsPathError(locations, link,
		"library target is not a regular file inside the payload"),
		"an in-drive link pointing outside the payload is refused");

	const fs::path quoted = fixture.drive / "plugins/quoted\"name.dll";
	EditFixture::writeFile(quoted, "MZ quoted name\n");
	harness.expect(throwsPathError(locations, quoted,
		"library path is not a single Wine command token"),
		"a quote in the library name is refused");
}
