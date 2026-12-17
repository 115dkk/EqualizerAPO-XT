/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "ProcessorFloor.h"
#include "ProcessorFloorGovernor.h"

#include <atomic>
#include <utility>

#ifdef _WIN32
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <shlobj.h>
#include <sddl.h>
#include "platform/windows/Win32Resource.h"
#include "services/logging/Logging.h"
#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Ole32.lib")
#endif

namespace eapo::power
{
	namespace
	{
		std::atomic<bool> active{false};
		std::atomic<uint64_t> blocks{0};
		std::atomic<unsigned> worst{0};
		static_assert(std::atomic<uint64_t>::is_always_lock_free);
		static_assert(std::atomic<unsigned>::is_always_lock_free);

#ifdef _WIN32
		struct Settings
		{
			IProcessorPowerPolicy* policy = nullptr;
			std::wstring directory;
			std::optional<std::wstring> (*schemeReader)() noexcept = nullptr;
			bool ownershipAvailable = true;
			std::wstring testMutexName;
		};

		// No static owner can stop a thread from DllMain. The last lease deletes
		// the controller while holding the lifecycle lock, just like FanOut.
		std::mutex lifetimeMutex;
		Settings settings;
		unsigned leases = 0;

		struct Controller
		{
			IProcessorPowerPolicy& policy;
			bool manual;
			std::atomic<bool> ownershipAvailable;
			std::optional<std::wstring> (*schemeReader)() noexcept;
			std::wstring directory;
			std::wstring markerPath;
			std::wstring scheme;
			CoreClass target;
			std::atomic<CoreClass> requestedTarget;
			ProcessorFloorGovernor governor{0};
			unsigned base = 0;
			unsigned last = 0;
			std::optional<unsigned> uncertainWrite;
			bool ready = false;
			bool ownsMutex = false;
			bool applyPending = false;
			bool restorePending = false;
			bool unavailableLogged = false;
			winutil::UniqueHandle ownership;
			winutil::UniqueHandle wake;
			winutil::UniqueHandle completed;
			std::thread worker;
			// The event publishes the requested target; requests are serialized by
			// lifetimeMutex and acknowledged before the next request is made.
			std::atomic<unsigned> request{0};

			explicit Controller(CoreClass target)
				: policy(settings.policy != nullptr ? *settings.policy : systemProcessorPowerPolicy()),
				  manual(settings.policy != nullptr), ownershipAvailable(settings.ownershipAvailable),
				  schemeReader(settings.schemeReader != nullptr ? settings.schemeReader : activeProcessorPowerScheme),
				  directory(settings.directory), target(target), requestedTarget(target)
			{
				wake.reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
				completed.reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
				if (!wake || !completed)
					throw std::runtime_error("Processor floor event creation failed");
			}

			// The audio service never rotates its log, so what happens in normal
			// operation (ready, raised, lowered, restored, on battery, another
			// process has the setting) is trace output. Only what keeps the
			// management from working is logged, once until it works again.
			void unavailable(const wchar_t* reason, bool routine = false)
			{
				if (!unavailableLogged)
				{
					if (routine)
						TraceF(L"Processor minimum management: unavailable: %s", reason);
					else
						LogF(L"Processor minimum management: unavailable: %s", reason);
					unavailableLogged = true;
				}
			}

			// The marker belongs to whichever process holds the setting: another
			// process of the same account shares the file, and its raised value
			// must stay recoverable.
			void removeMarker() noexcept
			{
				if (ownsMutex && !markerPath.empty())
					DeleteFileW(markerPath.c_str());
			}

			bool prepareDirectory()
			{
				if (directory.empty())
				{
					if (manual)
						return false;
					// The power plan and the ownership mutex are machine-wide, and the
					// hosts run under different accounts (the audio service as LOCAL
					// SERVICE, the ASIO host as the user). The marker therefore lives
					// under ProgramData, in a folder every user may write, so the next
					// host of any account can recover what a dead one left raised.
					winutil::UniqueCoTaskMemPtr<wchar_t> shared;
					if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, shared.put())) || !shared)
						return false;
					// Not under ProgramData\EqualizerAPO-XT: the device backups make
					// that folder writable by administrators only (WindowsRegistry.cpp,
					// openBackupDirectory), and creating it here first would leave it
					// unprotected.
					directory = std::wstring(shared.get()) + L"\\EqualizerAPO-XT Power";
					PSECURITY_DESCRIPTOR descriptor = nullptr;
					// Administrators and SYSTEM: full control. Users: modify, inherited
					// by the files, so one account can replace or delete another's marker.
					if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
						L"D:(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)(A;OICI;0x1301bf;;;BU)",
						SDDL_REVISION_1, &descriptor, nullptr))
						return false;
					SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
					const bool made = CreateDirectoryW(directory.c_str(), &attributes) || GetLastError() == ERROR_ALREADY_EXISTS;
					LocalFree(descriptor);
					if (!made)
						return false;
				}
				else if (!CreateDirectoryW(directory.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
					return false;
				// A junction planted under the folder's name would send the marker
				// somewhere else.
				const DWORD attributes = GetFileAttributesW(directory.c_str());
				if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0
					|| (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
					return false;
				markerPath = directory + L"\\processor-floor.txt";
				return true;
			}

			bool writeMarker(unsigned value)
			{
				if (markerPath.empty())
					return false;
				std::string schemeText;
				for (wchar_t character : scheme)
				{
					if (character > 127)
						return false;
					schemeText.push_back(static_cast<char>(character));
				}
				std::ostringstream text;
				text << schemeText << '\n'
					<< (target == CoreClass::Performance ? 1 : 0) << ' ' << base << ' ' << last << ' ' << value << '\n';
				const std::string bytes = text.str();
				// The folder is writable by every user, and the audio service writes
				// here too. A user could leave a symbolic link under a name this
				// code is known to create, and a file opened through it would be
				// truncated wherever it points. So the temporary file gets a name
				// that cannot be known in advance and is only ever created new
				// (CREATE_NEW fails on a link that is already there), and the
				// rename replaces whatever holds the marker's name, a link included,
				// without following it.
				LARGE_INTEGER counter{};
				QueryPerformanceCounter(&counter);
				const std::wstring temporary = markerPath + L"." + std::to_wstring(GetCurrentProcessId())
					+ L"." + std::to_wstring(static_cast<unsigned long long>(counter.QuadPart)) + L".tmp";
				winutil::UniqueHandle file(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
					CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
				DWORD written = 0;
				if (!file)
					return false;
				const bool stored = WriteFile(file.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr)
					&& written == bytes.size() && FlushFileBuffers(file.get());
				file.reset();
				if (stored && MoveFileExW(temporary.c_str(), markerPath.c_str(),
					MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE)
					return true;
				DeleteFileW(temporary.c_str());
				return false;
			}

			DWORD openOwnershipMutex(const wchar_t* name)
			{
				// audit #669 TD-121: audiodg runs as LOCAL SERVICE, other hosts as
				// the user. Authenticated users need only wait and release (0x100001).
				constexpr wchar_t security[] = L"D:P(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;BA)(A;;0x00100001;;;AU)";
				winutil::UniqueLocalPtr<void> descriptor;
				if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(security, SDDL_REVISION_1, descriptor.put(), nullptr))
					return GetLastError();
				SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), descriptor.get(), FALSE};
				ownership.reset(CreateMutexW(&attributes, FALSE, name));
				if (!ownership && GetLastError() == ERROR_ACCESS_DENIED)
					ownership.reset(OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, name));
				return ownership ? ERROR_SUCCESS : GetLastError();
			}

			bool takeOwnership()
			{
				if (ownsMutex)
					return true;
				// Another process holding the setting is normal operation; a mutex
				// that cannot be created or waited on is a fault.
				bool heldElsewhere = false;
				if (manual && settings.testMutexName.empty())
				{
					ownsMutex = ownershipAvailable.load(std::memory_order_relaxed);
					heldElsewhere = !ownsMutex;
				}
				else
				{
					if (!ownership && openOwnershipMutex(manual ? settings.testMutexName.c_str()
						: L"Global\\EqualizerAPO-XT.ProcessorFloor") == ERROR_ACCESS_DENIED)
					{
						unavailable(L"the ownership mutex is held by another account");
						return false;
					}
					if (ownership)
					{
						const DWORD result = WaitForSingleObject(ownership.get(), 0);
						ownsMutex = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
						heldElsewhere = result == WAIT_TIMEOUT;
					}
				}
				if (!ownsMutex)
				{
					if (heldElsewhere)
						unavailable(L"another process owns the setting", true);
					else
						unavailable(L"the ownership mutex is unavailable");
				}
				return ownsMutex;
			}

			// Whether the marker says a manager raised this scheme and class to
			// `current`. Read without the mutex, so only a hint: the holder may
			// be rewriting the file, in which case the next window asks again.
			bool raisedByAnotherManager(unsigned current)
			{
				if (markerPath.empty())
					return false;
				std::wifstream input{std::filesystem::path(markerPath)};
				std::wstring savedScheme;
				unsigned savedClass = 2, savedBase = 101, savedPrevious = 101, savedWanted = 101;
				if (!(input >> std::setw(40) >> savedScheme >> savedClass >> savedBase >> savedPrevious >> savedWanted))
					return false;
				return savedScheme == scheme && savedClass == (target == CoreClass::Performance ? 1u : 0u)
					&& current > savedBase && (current == savedPrevious || current == savedWanted);
			}

			bool recover()
			{
				std::wifstream input{std::filesystem::path(markerPath)};
				std::wstring savedScheme;
				unsigned savedClass = 2, savedBase = 101, savedPrevious = 101, savedWanted = 101;
				if (input >> std::setw(40) >> savedScheme >> savedClass >> savedBase >> savedPrevious >> savedWanted)
				{
					if (savedClass <= 1 && savedBase <= savedPrevious && savedPrevious <= 100
						&& savedBase <= savedWanted && savedWanted <= 100)
					{
						const CoreClass savedTarget = savedClass == 1 ? CoreClass::Performance : CoreClass::Efficiency;
						const auto value = policy.read(savedScheme, savedTarget);
						if (!value || *value > 100)
						{
							// A scheme that was deleted leaves nothing to restore, and
							// keeping its marker would stop the management for good. Any
							// other failed read keeps the marker and is tried again.
							if (!policy.schemeExists(savedScheme))
							{
								input.close();
								removeMarker();
								return true;
							}
							unavailable(L"could not read the saved processor minimum");
							return false;
						}
						if (*value > savedBase && (*value == savedPrevious || *value == savedWanted))
						{
							if (!policy.write(savedScheme, savedTarget, savedBase))
							{
								unavailable(L"could not restore the saved processor minimum");
								return false;
							}
							TraceF(L"Processor minimum restored to %u%%", savedBase);
						}
						else if (*value == savedBase && (savedPrevious > savedBase || savedWanted > savedBase))
						{
							// The base may be stored without the scheme having been
							// activated with it: an earlier restore can fail after it
							// stored the value. Writing it again applies it, and the
							// marker stays until that has worked.
							if (!policy.write(savedScheme, savedTarget, savedBase))
							{
								unavailable(L"could not apply the restored processor minimum");
								return false;
							}
						}
					}
				}
				input.close();
				removeMarker();
				return true;
			}

			// A process that cannot manage the setting must not keep another
			// process, which could, locked out until this one exits.
			void dropOwnership() noexcept
			{
				if (ownsMutex && ownership)
					ReleaseMutex(ownership.get());
				ownership.reset();
				ownsMutex = false;
			}

			// A marker left by a start that could not finish its recovery: that
			// recovery is retried even while nothing is being processed.
			bool recoveryPending() const noexcept
			{
				return !ready && !markerPath.empty()
					&& GetFileAttributesW(markerPath.c_str()) != INVALID_FILE_ATTRIBUTES;
			}

			bool start()
			{
				if (!takeOwnership())
					return false;
				// The mutex guards the marker and a raised value. A process that
				// has raised nothing lets go of it, so that of two processes that
				// are both playing, the one whose chain needs the raise can take it.
				const bool started = startOwned();
				dropOwnership();
				return started;
			}

			bool startOwned()
			{
				if (!prepareDirectory())
				{
					unavailable(L"recovery marker directory unavailable");
					return false;
				}
				// Recovery only restores AC indices, including on battery and in
				// inactive schemes. It must finish before a new marker can replace it.
				if (!recover())
					return false;
				if (!policy.onMains())
				{
					unavailable(L"running on battery or power status unavailable", true);
					return false;
				}
				const auto currentScheme = schemeReader();
				const auto value = currentScheme ? policy.read(*currentScheme, target) : std::nullopt;
				if (!value || *value > 100)
				{
					unavailable(L"could not read the active processor minimum");
					return false;
				}
				if (!policy.writable(*currentScheme, target))
				{
					unavailable(L"this account may not change the power plan");
					return false;
				}
				scheme = *currentScheme;
				base = last = *value;
				uncertainWrite.reset();
				governor.rebase(base);
				ready = true;
				unavailableLogged = false;
				TraceF(L"Processor minimum management: ready, %s cores, base %u%%",
					target == CoreClass::Performance ? L"performance" : L"efficiency", base);
				return true;
			}

			bool userChanged(unsigned current)
			{
				if (uncertainWrite)
				{
					if (current == *uncertainWrite)
					{
						// Stored, but the scheme was never activated with it.
						last = current;
						applyPending = true;
					}
					uncertainWrite.reset();
					if (current == last)
					{
						if (last > base)
							writeMarker(last);
						else
							removeMarker();
					}
				}
				if (current == last)
					return false;
				base = last = current;
				applyPending = false;
				restorePending = false;
				governor.rebase(base);
				removeMarker();
				// Nothing this manager raised is in force any more.
				dropOwnership();
				return true;
			}

			bool restore()
			{
				if (!ready)
					return true;
				if (last == base && !uncertainWrite)
				{
					removeMarker();
					return true;
				}
				// Never transfer a previous scheme's minimum into a new scheme.
				const auto value = policy.read(scheme, target);
				if (!value || *value > 100)
				{
					if (policy.schemeExists(scheme))
						return false;
					// The scheme that was raised has been deleted: nothing is left
					// to restore, and waiting for it would stop the management and
					// keep other hosts out.
					last = base;
					uncertainWrite.reset();
					applyPending = false;
					restorePending = false;
					removeMarker();
					dropOwnership();
					return true;
				}
				// A base this manager stored itself, without the scheme being
				// activated with it, is not the user's change.
				if (!(restorePending && *value == base) && userChanged(*value))
					return true;
				if (!policy.write(scheme, target, base))
				{
					const auto stored = policy.read(scheme, target);
					restorePending = !stored || *stored == base;
					unavailable(L"could not restore the processor minimum");
					return false;
				}
				last = base;
				applyPending = false;
				restorePending = false;
				removeMarker();
				dropOwnership();
				TraceF(L"Processor minimum restored to %u%%", base);
				return true;
			}

			void tick(bool sample)
			{
				const FloorWindow window{blocks.exchange(0, std::memory_order_relaxed),
					worst.exchange(0, std::memory_order_relaxed)};
				const CoreClass requested = requestedTarget.load(std::memory_order_relaxed);
				if (target != requested)
				{
					if (!restore())
						return;
					target = requested;
					ready = false;
				}
				// Nothing is being processed here and nothing is raised: another
				// process that is playing may manage the setting meanwhile. The
				// next block takes it back.
				if (sample && window.blocks == 0 && !recoveryPending()
					&& (!ready || (last == base && !uncertainWrite && !restorePending)))
				{
					if (ready)
					{
						removeMarker();
						ready = false;
					}
					dropOwnership();
					return;
				}
				if (!ready && !start())
					return;
				if (restorePending)
				{
					restore();
					return;
				}
				const auto currentScheme = schemeReader();
				if (!currentScheme)
					return;
				if (*currentScheme != scheme)
				{
					if (!restore())
						return;
					ready = false;
					start();
					return;
				}
				if (!policy.onMains() || !sample)
					return;
				const auto value = policy.read(scheme, target);
				if (!value || *value > 100)
				{
					unavailable(L"could not read the processor minimum");
					return;
				}
				if (!ownsMutex && *value != last && raisedByAnotherManager(*value))
				{
					// Another process holds the setting raised: that is not the
					// user's value. If its owner is gone the mutex can be taken,
					// and what it left is recovered here.
					if (takeOwnership())
					{
						recover();
						dropOwnership();
					}
					return;
				}
				if (userChanged(*value))
					return;
				const unsigned wanted = governor.observe(window);
				if (wanted == last && applyPending)
				{
					// The value was stored but the scheme was not activated with it.
					if (policy.write(scheme, target, wanted))
					{
						applyPending = false;
						unavailableLogged = false;
						TraceF(L"Processor minimum applied at %u%%", wanted);
					}
					return;
				}
				if (wanted == last)
					return;
				if (wanted == base)
				{
					restore();
					return;
				}
				if (last == base && !uncertainWrite && !ownsMutex)
				{
					if (!takeOwnership())
						return;      // another process has the setting raised
					// The process that held the setting before may have died with a
					// value raised: its marker is recovered first, and the base is
					// read again, before this one raises anything.
					const bool recovered = recover();
					const auto fresh = recovered ? policy.read(scheme, target) : std::nullopt;
					if (!fresh || *fresh > 100)
					{
						dropOwnership();
						return;
					}
					if (*fresh != base)
					{
						base = last = *fresh;
						governor.rebase(base);
						dropOwnership();
						return;
					}
				}
				// Persist the intended value before changing power policy: a crash
				// between either operation leaves a marker that is safe to compare.
				if (!writeMarker(wanted))
				{
					unavailable(L"could not write the recovery marker");
					// Nothing is raised yet: a process that can write its marker
					// may manage the setting instead.
					if (last == base && !uncertainWrite)
						dropOwnership();
					return;
				}
				if (!policy.write(scheme, target, wanted))
				{
					// PowerWriteACValueIndex may succeed while activation fails. Keep
					// ownership of that stored value so teardown can still restore it.
					uncertainWrite = wanted;
					const auto stored = policy.read(scheme, target);
					if (stored && *stored <= 100)
						userChanged(*stored);
					applyPending = last == wanted;
					unavailable(L"could not apply the processor minimum");
					// The write stored nothing and nothing else is raised: another
					// process may manage the setting instead of waiting for this
					// one to stop playing.
					if (last == base && !uncertainWrite && !restorePending)
						dropOwnership();
					return;
				}
				const bool raised = wanted > last;
				last = wanted;
				applyPending = false;
				TraceF(raised ? L"Processor minimum raised to %u%%" : L"Processor minimum lowered to %u%%", wanted);
			}

			void serve() noexcept
			{
				try { start(); }
				catch (...) { unavailable(L"initialization failed"); }
				SetEvent(completed.get());
				for (;;)
				{
					const DWORD wait = WaitForSingleObject(wake.get(), manual ? INFINITE : 2000);
					const unsigned action = request.exchange(0, std::memory_order_acquire);
					if (action == 3 || wait == WAIT_FAILED)
						break;
					try { tick(action != 2); }
					catch (...) { unavailable(L"control window failed"); }
					if (action != 0)
						SetEvent(completed.get());
				}
				try { if (!restore()) restore(); }
				catch (...) { unavailable(L"cleanup failed"); }
				if (ownsMutex && ownership)
					ReleaseMutex(ownership.get());
			}

			void awaitCompletion()
			{
				while (WaitForSingleObject(completed.get(), 20) == WAIT_TIMEOUT)
				{
				}
			}

			void command(unsigned action)
			{
				request.store(action, std::memory_order_release);
				SetEvent(wake.get());
				awaitCompletion();
			}

			~Controller()
			{
				if (worker.joinable())
				{
					request.store(3, std::memory_order_release);
					SetEvent(wake.get());
					worker.join();
				}
			}
		};

		Controller* controller = nullptr;

		void releaseLease() noexcept
		{
			std::lock_guard<std::mutex> lock(lifetimeMutex);
			if (--leases != 0)
				return;
			active.store(false, std::memory_order_relaxed);
			delete controller;
			controller = nullptr;
			blocks.store(0, std::memory_order_relaxed);
			worst.store(0, std::memory_order_relaxed);
		}
#endif
	}

	ProcessorFloor::Lease ProcessorFloor::Lease::acquire(CoreClass target)
	{
#ifdef _WIN32
		std::lock_guard<std::mutex> lock(lifetimeMutex);
		if (leases == 0)
		{
			try
			{
				auto pending = std::make_unique<Controller>(target);
				pending->worker = std::thread([value = pending.get()] { value->serve(); });
				pending->awaitCompletion();
				controller = pending.release();
				blocks.store(0, std::memory_order_relaxed);
				worst.store(0, std::memory_order_relaxed);
				active.store(true, std::memory_order_relaxed);
			}
			catch (...)
			{
				return {};
			}
		}
		else if (controller->requestedTarget != target)
		{
			controller->requestedTarget = target;
			controller->command(2);
		}
		++leases;
		return Lease(true);
#else
		(void)target;
		return {};
#endif
	}

	ProcessorFloor::Lease::~Lease()
	{
#ifdef _WIN32
		if (held)
			releaseLease();
#endif
	}

	ProcessorFloor::Lease::Lease(Lease&& other) noexcept : held(std::exchange(other.held, false)) {}

	ProcessorFloor::Lease& ProcessorFloor::Lease::operator=(Lease&& other) noexcept
	{
		if (this != &other)
		{
#ifdef _WIN32
			if (held)
				releaseLease();
#endif
			held = std::exchange(other.held, false);
		}
		return *this;
	}

	void ProcessorFloor::noteBlock(uint64_t blockTicks, uint64_t budgetTicks) noexcept
	{
		if (!active.load(std::memory_order_relaxed))
			return;
		if (budgetTicks == 0)
			return;
		// Ordinary QPC intervals fit the fast multiply. For large synthetic
		// counters, binary long division keeps the thresholds exact without
		// requiring a platform-specific 128-bit integer or overflowing.
		unsigned share;
		if (blockTicks <= UINT64_MAX / 1000)
			share = static_cast<unsigned>((std::min)(blockTicks * 1000 / budgetTicks, uint64_t(65535)));
		else if (blockTicks / budgetTicks >= 66)
			share = 65535;
		else
		{
			const uint64_t remainder = blockTicks % budgetTicks;
			uint64_t accumulated = 0;
			unsigned fraction = 0;
			for (unsigned bit = 512; bit != 0; bit >>= 1)
			{
				fraction *= 2;
				if (accumulated >= budgetTicks - accumulated)
				{
					accumulated -= budgetTicks - accumulated;
					++fraction;
				}
				else
					accumulated += accumulated;
				if ((1000 & bit) != 0)
				{
					if (accumulated >= budgetTicks - remainder)
					{
						accumulated -= budgetTicks - remainder;
						++fraction;
					}
					else
						accumulated += remainder;
				}
			}
			share = (std::min)(static_cast<unsigned>(blockTicks / budgetTicks) * 1000 + fraction, 65535u);
		}
		blocks.fetch_add(1, std::memory_order_relaxed);
		unsigned previous = worst.load(std::memory_order_relaxed);
		while (previous < share && !worst.compare_exchange_weak(previous, share, std::memory_order_relaxed))
		{
		}
	}

	bool ProcessorFloor::TestHooks::install(IProcessorPowerPolicy* policy, const std::wstring& markerDirectory,
		SchemeReader schemeReader, bool ownershipAvailable, const std::wstring& testMutexName)
	{
#ifdef _WIN32
		std::lock_guard<std::mutex> lock(lifetimeMutex);
		if (leases != 0 || (policy != nullptr && schemeReader == nullptr))
			return false;
		settings = {policy, markerDirectory, schemeReader, ownershipAvailable, testMutexName};
		return true;
#else
		(void)policy;
		(void)markerDirectory;
		(void)schemeReader;
		(void)ownershipAvailable;
		(void)testMutexName;
		return false;
#endif
	}

	void ProcessorFloor::TestHooks::step()
	{
#ifdef _WIN32
		std::lock_guard<std::mutex> lock(lifetimeMutex);
		if (controller != nullptr && controller->manual)
			controller->command(1);
#endif
	}

	void ProcessorFloor::TestHooks::setOwnershipAvailable(bool available)
	{
#ifdef _WIN32
		std::lock_guard<std::mutex> lock(lifetimeMutex);
		settings.ownershipAvailable = available;
		if (controller != nullptr && controller->manual)
			controller->ownershipAvailable.store(available, std::memory_order_relaxed);
#else
		(void)available;
#endif
	}

	bool ProcessorFloor::TestHooks::reset()
	{
		return install(nullptr, {}, nullptr);
	}
}
