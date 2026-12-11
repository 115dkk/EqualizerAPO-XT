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

#include "stdafx.h"
#include "text/WideString.h"
#include "platform/windows/TextEncoding.h"
#ifdef _DEBUG
#include <stdlib.h>
#include <crtdbg.h>
#endif
#include <cstdlib>
#include <exception>
#include <iostream>
#include <fstream>
#include <algorithm>
#include <iomanip>
#include <numeric>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>
#include <avrt.h>
#include <tclap/CmdLine.h>

#include "version.h"
#include "engine/FilterEngine.h"
#include "services/logging/Logging.h"
#include "diagnostics/performance/PrecisionTimer.h"
#include "runtime/memory/AlignedMemory.h"
#include "runtime/concurrency/RealtimeFanOut.h"
#include "diagnostics/performance/PerfProfile.h"
#include "audio/io/SndfileRAII.h"
#include "BatchPlan.h"
#include "OutputFormat.h"

using std::cerr;
using std::cout;
using std::log10;
using std::max;
using std::min;
using std::string;
using std::stringstream;
using std::vector;
using std::wstring;

int main(int argc, char** argv)
{
	try
	{
		// Audit #250 F019: one display-version rule for all binaries (version.h).
		stringstream versionStream;
		versionStream << eapoDisplayVersion();
		TCLAP::CmdLine cmd("Benchmark generates a linear sine sweep or reads from the given input file. "
			"It then filters the waveform using the Equalizer APO filter configuration "
			"and finally writes to the given file or into the user's temp directory.", ' ', versionStream.str());

		TCLAP::SwitchArg noPauseArg("", "nopause", "Do not wait for key press at the end", cmd);
		TCLAP::SwitchArg verboseArg("v", "verbose", "Print trace and error messages to console instead of logfile", cmd);
		TCLAP::SwitchArg profileArg("", "profile", "Enable per-stage performance instrumentation (FilterEngine + filter breakdown)", cmd);
		TCLAP::ValueArg<unsigned> repeatArg("", "repeat", "Number of times to repeat the processing loop for averaging (Default: 1)", false, 1, "integer", cmd);
		TCLAP::ValueArg<string> dumpCsvArg("", "dump-batches", "Path to a CSV file to write per-batch timings to", false, "", "string", cmd);
		TCLAP::ValueArg<string> configPathArg("", "config-path", "Override config directory; bypasses the registry ConfigPath lookup so the run is portable across machines", false, "", "string", cmd);
		TCLAP::ValueArg<string> guidArg("", "guid", "Endpoint GUID to use when parsing configuration (Default: <empty>)", false, "", "string", cmd);
		TCLAP::ValueArg<string> connectionnameArg("", "connectionname", "Connection name to use when parsing configuration (Default: File output)", false, "File output", "string", cmd);
		TCLAP::ValueArg<string> devicenameArg("", "devicename", "Device name to use when parsing configuration (Default: Benchmark)", false, "Benchmark", "string", cmd);
		TCLAP::ValueArg<unsigned> batchsizeArg("", "batchsize", "Number of frames processed in one batch (Default: 65536)", false, 65536, "integer", cmd);
		TCLAP::ValueArg<string> outputArg("o", "output", "File to write sound data to", false, "", "string", cmd);
		TCLAP::ValueArg<string> formatArg("", "format", "Sample format of the output file: pcm16, pcm24 or float32 (Default: pcm16). "
			"float32 keeps the engine's output samples unchanged, so use it when the output is an impulse response to be loaded as a filter again",
			false, "pcm16", "pcm16|pcm24|float32", cmd);
		TCLAP::ValueArg<string> inputArg("i", "input", "File to load sound data from instead of generating sweep", false, "", "string", cmd);
		TCLAP::ValueArg<unsigned> rateArg("r", "rate", "Sample rate of generated sweep (Default: 44100)", false, 44100, "integer", cmd);
		TCLAP::ValueArg<float> toArg("t", "to", "End frequency of generated sweep in Hz (Default: 20000.0)", false, 20000.0f, "float", cmd);
		TCLAP::ValueArg<float> fromArg("f", "from", "Start frequency of generated sweep in Hz (Default: 1.0)", false, 1.0f, "float", cmd);
		TCLAP::ValueArg<float> lengthArg("l", "length", "Length of generated sweep in seconds (Default: 200.0)", false, 200.0f, "float", cmd);
		TCLAP::ValueArg<unsigned> channelArg("c", "channels", "Number of channels of generated sweep (Default: 2)", false, 2, "integer", cmd);
		TCLAP::SwitchArg realtimeArg("", "realtime", "Start each batch at the time an audio device would ask for it and sleep in between, so the batches meet the processor as cold as they do in the audio service (the run then takes as long as the audio)", cmd);
		TCLAP::SwitchArg cpuMinimumArg("", "cpu-minimum", "Let the engine adjust the power plan's minimum processor state while it processes, as the Editor's CPU management option does; without it the option is off whatever the registry says", cmd);
		TCLAP::SwitchArg efficiencyCoresArg("", "efficiency-cores", "Keep the processing on the efficiency cores, as the Editor's CPU management option does; without it the option is off whatever the registry says", cmd);
		TCLAP::ValueArg<unsigned> fanOutFixedArg("", "fanout-fixed", "Wake this many convolution workers for every block instead of letting the count adapt; 0 processes on one thread", false, 0, "integer", cmd);

		cmd.parse(argc, argv);

		if (fanOutFixedArg.isSet())
		{
			eapo::rt::FanOut::setWorkerLimitForTests(fanOutFixedArg.getValue());
			eapo::rt::FanOut::setGovernorEnabledForTests(false);
		}

		const std::optional<BenchmarkOutputFormat> outputFormat = parseBenchmarkOutputFormat(formatArg.getValue());
		if (!outputFormat)
		{
			cerr << "Unknown output format \"" << formatArg.getValue() << "\": use pcm16, pcm24 or float32\n";
			return 1;
		}

		bool verbose = verboseArg.getValue();
		Logging::set(stderr, verbose, true, true);
#ifdef _DEBUG
		_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
		// _CrtSetBreakAlloc(3318);
#endif

		unsigned sampleRate;
		unsigned channelCount;
		unsigned channelMask;
		unsigned frameCount;
		float length;
		vector<float> buf;

		cout << "Benchmark " << eapoDisplayVersion() << "\n";

		cout << "Run \"" << argv[0] << " -h\" to show usage info\n\n";

		string input = inputArg.getValue();
		if (input != "")
		{
			cout << "Reading sound data from " << input << "\n";

			PrecisionTimer timer;
			timer.start();

			SF_INFO info = {};
			sndfile::Handle inFile(sf_open(input.c_str(), SFM_READ, &info));
			if (!inFile)
			{
				cerr << sf_strerror(nullptr);
				return 1;
			}

			sampleRate = info.samplerate;
			channelCount = info.channels;
			channelMask = 0;
			frameCount = (unsigned)info.frames;
			length = float(frameCount) / sampleRate;

			buf.resize((size_t)frameCount * channelCount);

			// sf_readf_float returns 0 once the file ends early or a read fails;
			// the loop has to stop there instead of spinning (audit #348 TD-70).
			sf_count_t numRead = 0;
			while (numRead < frameCount)
			{
				const sf_count_t read = sf_readf_float(inFile.get(), buf.data() + numRead * channelCount, frameCount - numRead);
				if (read <= 0)
				{
					cerr << "Reading " << input << " stopped after " << numRead << " of " << frameCount
						<< " frames: " << sf_strerror(inFile.get()) << "\n";
					return 1;
				}
				numRead += read;
			}

			double readTime = timer.stop();
			cout << "Reading input file took " << readTime << " seconds\n";
		}
		else
		{
			sampleRate = rateArg.getValue();
			channelMask = 0;
			channelCount = channelArg.getValue();
			float sweepFrom = fromArg.getValue();
			float sweepTo = toArg.getValue();
			float sweepDiff = sweepTo - sweepFrom;
			length = lengthArg.getValue();
			frameCount = (unsigned)(length * sampleRate);

			cout << "No input file given, so generating linear sine sweep from " << sweepFrom << " to " << sweepTo << " Hz over " << length << " seconds\n";

			PrecisionTimer timer;
			timer.start();

			buf.resize((size_t)frameCount * channelCount);
			for (unsigned i = 0; i < frameCount; i++)
			{
				double t = i * 1.0 / sampleRate;
				float s = static_cast<float>(sin(((sweepFrom + sweepDiff * (t / length) / 2) * t) * 2 * std::numbers::pi_v<double>));

				for (unsigned j = 0; j < channelCount; j++)
					buf[i * channelCount + j] = s;
			}

			double genTime = timer.stop();
			cout << "Generating sweep took " << genTime << " seconds\n";
		}

		unsigned batchsize = batchsizeArg.getValue();
		if (batchsize == 0)
		{
			cerr << "Batch size must be greater than zero\n";
			return 1;
		}
		const BenchmarkBatchPlan batchPlan = planBenchmarkBatches(frameCount, batchsize);
		const unsigned timedFrameCount = batchPlan.timedFrames;
		if (frameCount == 0)
		{
			cerr << "Input contains no frames\n";
			return 1;
		}

		vector<float> buf2((size_t)frameCount * channelCount, 0.0f);

		PrecisionTimer timer;
		timer.start();
		{
			FilterEngine engine;
			wstring deviceName = wintext::toWideString(devicenameArg.getValue(), CP_ACP);
			wstring connectionName = wintext::toWideString(connectionnameArg.getValue(), CP_ACP);
			wstring deviceGuid = wintext::toWideString(guidArg.getValue(), CP_ACP);
			wstring customConfigPath = wintext::toWideString(configPathArg.getValue(), CP_ACP);
			if (!customConfigPath.empty())
			{
				DWORD attrs = GetFileAttributesW(customConfigPath.c_str());
				if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY))
					customConfigPath += L"\\config.txt";
			}
			// Audit #250 A6: the engine assembles the Device: match key from
			// the parts (Benchmark's old hand-assembly had the name and
			// connection reversed relative to production).
			EngineSetup setup{EngineHost::Benchmark};
			setup.sampleRate = static_cast<float>(sampleRate);
			setup.inputChannelCount = channelCount;
			setup.realChannelCount = channelCount;
			setup.outputChannelCount = channelCount;
			setup.channelMask = channelMask;
			setup.maxFrameCount = batchsize;
			setup.customPath = customConfigPath;
			setup.deviceName = deviceName;
			setup.connectionName = connectionName;
			setup.deviceGuid = deviceGuid;
			// A measurement must not depend on what this machine's registry holds.
			setup.manageProcessorMinimum = cpuMinimumArg.getValue();
			setup.efficiencyCoreProcessing = efficiencyCoresArg.getValue();
			engine.initialize(setup);

			double initTime = timer.stop();
			if (!verbose)
				cout << "\nLoading configuration took " << initTime * 1000.0 << " ms\n";

			unsigned repeatCount = repeatArg.getValue();
			if (repeatCount < 1) repeatCount = 1;
			bool profileEnabled = profileArg.getValue();

			if (profileEnabled)
			{
				PerfProfile::reset();
				PerfProfile::enable();
			}

			cout << "\nProcessing " << (timedFrameCount > 0 ? timedFrameCount : frameCount) << " frames from " << channelCount << " channel(s)";
			if (repeatCount > 1)
				cout << " x" << repeatCount << " repetitions";
			cout << "\n";
			if (timedFrameCount == 0)
				cout << "The input is shorter than one " << batchsize
					<< "-frame batch: it is processed as one block and written to the output, with no timings.\n";
			else if (batchPlan.tailFrames > 0)
				cout << "The last " << batchPlan.tailFrames << " frame(s) do not fill a " << batchsize
					<< "-frame batch: they are processed once after the timed batches and written to the output,"
					" but left out of the timings so every measured batch stays comparable.\n";

			vector<double> batchTimes;
			batchTimes.reserve(((size_t)timedFrameCount / batchsize) * repeatCount);

			timer.start();

			PrecisionTimer batchTimer;
			// Where the scheduler ran the batches: shows whether --efficiency-cores
			// kept the processing thread on those cores.
			vector<size_t> batchesOnProcessor(256, 0);
			const bool realtime = realtimeArg.getValue();
			const HANDLE paceTimer = realtime ? CreateWaitableTimerExW(nullptr, nullptr,
				CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS) : nullptr;
			// The audio service calls the engine on an MMCSS thread; the class decides
			// which cores and clock speed Windows gives a thread that sleeps most of
			// the time, so a paced run asks for the same class.
			DWORD mmcssTaskIndex = 0;
			const HANDLE mmcssTask = realtime ? AvSetMmThreadCharacteristicsW(L"Pro Audio", &mmcssTaskIndex) : nullptr;
			if (realtime && mmcssTask == nullptr)
				cout << "MMCSS registration failed (error " << GetLastError() << "); the paced run uses a normal thread\n";
			LARGE_INTEGER paceFrequency = {}, paceStart = {};
			QueryPerformanceFrequency(&paceFrequency);
			QueryPerformanceCounter(&paceStart);
			unsigned long long pacedBatches = 0;
			for (unsigned r = 0; r < repeatCount; r++)
			{
				for (unsigned i = 0; i < timedFrameCount; i += batchsize)
				{
					batchTimer.start();
					engine.process(buf2.data() + i * channelCount, buf.data() + i * channelCount, batchsize);
					batchTimes.push_back(batchTimer.stop());
					++batchesOnProcessor[GetCurrentProcessorNumber() % batchesOnProcessor.size()];
					if (paceTimer != nullptr)
					{
						// Wait for the start of the next batch on the audio clock. A late
						// batch is not waited for; the schedule itself never drifts.
						++pacedBatches;
						LARGE_INTEGER now = {};
						QueryPerformanceCounter(&now);
						const double due = static_cast<double>(pacedBatches) * batchsize / sampleRate;
						const double elapsed = static_cast<double>(now.QuadPart - paceStart.QuadPart) / paceFrequency.QuadPart;
						if (due > elapsed)
						{
							LARGE_INTEGER wait = {};
							wait.QuadPart = -static_cast<LONGLONG>((due - elapsed) * 1e7);
							if (wait.QuadPart < 0 && SetWaitableTimer(paceTimer, &wait, 0, nullptr, nullptr, FALSE))
								WaitForSingleObject(paceTimer, INFINITE);
						}
					}
				}
			}

			double time = timer.stop();
			if (paceTimer != nullptr)
				CloseHandle(paceTimer);
			if (mmcssTask != nullptr)
				AvRevertMmThreadCharacteristics(mmcssTask);

			if (profileEnabled)
				PerfProfile::disable();

			// The tail continues the last repetition as one whole batch padded
			// with silence, and only its first tailFrames frames are kept. A
			// shorter block would not do: the convolution filters are built for
			// one block length and mute any other (ConvolverBank::admit), which
			// is harmless in the audio service, where LockForProcess fixes the
			// length, but would silence a rendered impulse response's end here.
			// Every filter is causal, so the padding does not change the kept
			// frames.
			if (batchPlan.tailFrames > 0)
			{
				vector<float> tailIn((size_t)batchsize * channelCount, 0.0f);
				vector<float> tailOut((size_t)batchsize * channelCount, 0.0f);
				const size_t tailSamples = (size_t)batchPlan.tailFrames * channelCount;
				std::copy_n(buf.data() + (size_t)timedFrameCount * channelCount, tailSamples, tailIn.data());
				engine.process(tailOut.data(), tailIn.data(), batchsize);
				std::copy_n(tailOut.data(), tailSamples, buf2.data() + (size_t)timedFrameCount * channelCount);
			}

			if (timedFrameCount > 0)
			{
				const double totalAudio = static_cast<double>(timedFrameCount) / sampleRate * repeatCount;
				// A paced run sleeps between batches, so only the batches themselves count.
				const double busy = realtime ? std::accumulate(batchTimes.begin(), batchTimes.end(), 0.0) : time;
				cout << timedFrameCount * channelCount * repeatCount << " samples processed in " << busy << " seconds\n";
				cout << "This is equivalent to " << 100.0f * busy / totalAudio << "% CPU load (one core) when processing in real time\n";
			}
			const unsigned realLatency = engine.getRealLatency();
			// The figures printed after this keep the stream's own precision.
			const std::streamsize streamPrecision = cout.precision();
			cout << "Real latency: " << realLatency << " samples (" << std::fixed
				<< std::setprecision(3) << 1000.0 * realLatency / sampleRate
				<< " ms)\n" << std::defaultfloat << std::setprecision(static_cast<int>(streamPrecision));
			if (verbose)
			{
				const vector<unsigned> latencyByChannel = engine.getRealLatencyByChannel();
				cout << "Real latency by output channel:";
				for (const unsigned channelLatency : latencyByChannel)
					cout << " " << channelLatency;
				cout << " samples\n";
			}

			if (!batchTimes.empty())
			{
				vector<double> sorted = batchTimes;
				std::sort(sorted.begin(), sorted.end());
				auto pick = [&](double pct) {
					size_t n = sorted.size();
					size_t idx = (size_t)(pct * (n - 1));
					return sorted[idx];
				};
				double sum = std::accumulate(sorted.begin(), sorted.end(), 0.0);
				double mean = sum / sorted.size();
				cout << "Batch timings (n=" << sorted.size() << ", " << batchsize << " frames each, microseconds):\n";
				cout << "  min:    " << sorted.front() * 1e6 << "\n";
				cout << "  median: " << pick(0.50) * 1e6 << "\n";
				cout << "  mean:   " << mean * 1e6 << "\n";
				cout << "  p95:    " << pick(0.95) * 1e6 << "\n";
				cout << "  p99:    " << pick(0.99) * 1e6 << "\n";
				cout << "  max:    " << sorted.back() * 1e6 << "\n";
			}

			if (profileEnabled)
				PerfProfile::report(cout);

			if (verbose)
			{
				cout << "Batches by logical processor:";
				for (size_t processor = 0; processor < batchesOnProcessor.size(); ++processor)
					if (batchesOnProcessor[processor] != 0)
						cout << " " << processor << ":" << batchesOnProcessor[processor];
				cout << "\n";
				cout << "Convolution fan-out: team of " << eapo::rt::FanOut::workerCount() << " workers";
				if (fanOutFixedArg.isSet())
					cout << ", fixed count\n";
				else
					cout << ", the last block woke " << eapo::rt::FanOut::lastWorkersWoken() << "\n";
			}

			string dumpCsvPath = dumpCsvArg.getValue();
			if (!dumpCsvPath.empty())
			{
				std::ofstream csv(dumpCsvPath);
				csv << "batch_index,seconds\n";
				for (size_t i = 0; i < batchTimes.size(); i++)
					csv << i << "," << batchTimes[i] << "\n";
				cout << "\nPer-batch timings written to " << dumpCsvPath << "\n";
			}

			const bool integerOutput = benchmarkOutputFormatIsInteger(*outputFormat);
			size_t clipCount = 0;
			float maxLevel = 0;
			for (size_t i = 0; i < buf2.size(); i++)
			{
				float f = fabs(buf2[i]);
				if (f > maxLevel)
					maxLevel = f;
				if (f > 1.0f)
					clipCount++;
			}

			if (maxLevel > 0.0f)
				cout << "Max output level: " << maxLevel << " (" << log10(maxLevel) * 20.0f << " dB)";
			else
				cout << "Max output level: 0 (silence)";
			if (clipCount > 0)
			{
				if (integerOutput)
					cout << " (" << clipCount << " samples clipped!)";
				else
					cout << " (" << clipCount << " samples above full scale, kept as they are in the float file)";
			}
			cout << "\n";

			string output = outputArg.getValue();
			if (output == "")
			{
				char temp[255];
				GetTempPathA(sizeof(temp) / sizeof(temp[0]), temp);

				output = temp;
				output += "testout.wav";
			}

			int subtype = SF_FORMAT_PCM_16;
			const char* formatName = "pcm16";
			switch (*outputFormat)
			{
			case BenchmarkOutputFormat::Pcm16:
				break;
			case BenchmarkOutputFormat::Pcm24:
				subtype = SF_FORMAT_PCM_24;
				formatName = "pcm24";
				break;
			case BenchmarkOutputFormat::Float32:
				subtype = SF_FORMAT_FLOAT;
				formatName = "float32";
				break;
			}

			cout << "\nWriting " << frameCount << " frames (" << formatName << ") to " << output << "\n";

			SF_INFO info = {frameCount, static_cast<int>(sampleRate), static_cast<int>(channelCount), SF_FORMAT_WAV | subtype, 0};
			sndfile::Handle outFile(sf_open(output.c_str(), SFM_WRITE, &info));
			if (!outFile)
			{
				cerr << sf_strerror(nullptr);
				return 1;
			}
			// Without this libsndfile wraps a sample above full scale round to
			// the opposite sign when it converts float to PCM.
			if (integerOutput)
				sf_command(outFile.get(), SFC_SET_CLIPPING, nullptr, SF_TRUE);

			sf_count_t numWritten = 0;
			while (numWritten < frameCount)
			{
				const sf_count_t written = sf_writef_float(outFile.get(), buf2.data() + numWritten * channelCount, frameCount - numWritten);
				if (written <= 0)
				{
					cerr << "Writing " << output << " stopped after " << numWritten << " of " << frameCount
						<< " frames: " << sf_strerror(outFile.get()) << "\n";
					return 1;
				}
				numWritten += written;
			}
		}

		if (!noPauseArg.getValue())
			std::system("pause");

		return 0;
	}
	catch (const TCLAP::ArgException& e)
	{
		cerr << "Error: " << e.error() << " for arg " << e.argId() << "\n";
		return -1;
	}
	catch (const std::exception& error)
	{
		cerr << "Unhandled exception: " << error.what() << "\n";
		return EXIT_FAILURE;
	}
	catch (...)
	{
		cerr << "Unhandled non-standard exception\n";
		return EXIT_FAILURE;
	}
}
