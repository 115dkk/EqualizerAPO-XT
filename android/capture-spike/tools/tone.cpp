// A test source for the capture spike: plays a sine through AAudio with a
// chosen usage and allowed-capture policy, from whatever UID runs it (Termux,
// for example). ALLOW_CAPTURE_BY_NONE is what apps such as Spotify and Chrome
// set, so this tone stands in for them when checking that a reroute mix still
// receives their audio.
//
//   tone <seconds> <hz> <all|system|none> <amplitude dBFS> [media|game|unknown]
#include <aaudio/AAudio.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv)
{
	if (argc < 5)
	{
		std::fprintf(stderr, "usage: tone <seconds> <hz> <all|system|none> <amplitude dBFS> [media|game|unknown]\n");
		return 2;
	}
	const double seconds = std::atof(argv[1]);
	const double hz = std::atof(argv[2]);
	const double amplitude = std::pow(10.0, std::atof(argv[4]) / 20.0);
	aaudio_allowed_capture_policy_t policy = AAUDIO_ALLOW_CAPTURE_BY_ALL;
	if (std::strcmp(argv[3], "system") == 0) policy = AAUDIO_ALLOW_CAPTURE_BY_SYSTEM;
	else if (std::strcmp(argv[3], "none") == 0) policy = AAUDIO_ALLOW_CAPTURE_BY_NONE;
	else if (std::strcmp(argv[3], "all") != 0) return 2;
	aaudio_usage_t usage = AAUDIO_USAGE_MEDIA;
	if (argc > 5 && std::strcmp(argv[5], "game") == 0) usage = AAUDIO_USAGE_GAME;
	// AAudio has no "unknown" usage constant; 0 is AudioAttributes.USAGE_UNKNOWN.
	if (argc > 5 && std::strcmp(argv[5], "unknown") == 0) usage = static_cast<aaudio_usage_t>(0);
	if (seconds <= 0 || seconds > 60 || hz <= 0 || amplitude <= 0 || amplitude > 1) return 2;

	AAudioStreamBuilder* builder = nullptr;
	if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) return 1;
	AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
	AAudioStreamBuilder_setSampleRate(builder, 48000);
	AAudioStreamBuilder_setChannelCount(builder, 2);
	AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
	AAudioStreamBuilder_setUsage(builder, usage);
	AAudioStreamBuilder_setContentType(builder, AAUDIO_CONTENT_TYPE_MUSIC);
	AAudioStreamBuilder_setAllowedCapturePolicy(builder, policy);
	AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_NONE);
	AAudioStream* stream = nullptr;
	const aaudio_result_t opened = AAudioStreamBuilder_openStream(builder, &stream);
	AAudioStreamBuilder_delete(builder);
	if (opened != AAUDIO_OK)
	{
		std::fprintf(stderr, "open failed: %s\n", AAudio_convertResultToText(opened));
		return 1;
	}
	const int rate = AAudioStream_getSampleRate(stream);
	const int channels = AAudioStream_getChannelCount(stream);
	std::printf("tone: rate=%d channels=%d policy=%s usage=%d amplitude=%.4f\n", rate, channels, argv[3],
		static_cast<int>(usage), amplitude);
	if (AAudioStream_requestStart(stream) != AAUDIO_OK) return 1;

	const int block = rate / 100;
	static float buffer[4800 * 8];
	if (block > 4800 || channels > 8) return 1;
	const long long totalFrames = static_cast<long long>(seconds * rate);
	const double step = 2.0 * 3.14159265358979323846 * hz / rate;
	double phase = 0.0;
	long long written = 0;
	while (written < totalFrames)
	{
		for (int frame = 0; frame < block; ++frame)
		{
			// A short fade at each end keeps the start and stop free of clicks.
			const long long position = written + frame;
			const double edge = std::fmin(1.0, std::fmin(position, totalFrames - position) / (0.01 * rate));
			const float value = static_cast<float>(amplitude * edge * std::sin(phase));
			phase += step;
			for (int channel = 0; channel < channels; ++channel)
				buffer[static_cast<size_t>(frame) * channels + channel] = value;
		}
		const aaudio_result_t result = AAudioStream_write(stream, buffer, block, 1000000000LL);
		if (result < 0)
		{
			std::fprintf(stderr, "write failed: %s\n", AAudio_convertResultToText(result));
			break;
		}
		written += result;
	}
	std::printf("tone: frames written=%lld xruns=%d\n", written, AAudioStream_getXRunCount(stream));
	AAudioStream_requestStop(stream);
	AAudioStream_close(stream);
	return 0;
}
