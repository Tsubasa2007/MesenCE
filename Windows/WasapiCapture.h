#pragma once

#include "Common.h"
#include "Core/Shared/Audio/AudioInput.h"
#include <atomic>
#include <thread>

class AudioInput;

//The default recording device (a microphone, or a line-in), captured through WASAPI in shared
//mode for the AudioInput: converted to stereo 16-bit at 44.1KHz on the capture thread, whatever
//the device's own format
class WasapiCapture final : public IAudioInputDevice
{
private:
	AudioInput* _input;
	std::thread _thread;
	std::atomic<bool> _run = false;

	void Capture();

public:
	WasapiCapture(AudioInput* input) : _input(input) {}
	~WasapiCapture() { Stop(); }

	void Start() override;
	void Stop() override;
};
