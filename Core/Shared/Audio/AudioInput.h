#pragma once
#include "pch.h"
#include <mutex>

//The PC's own sound input - its default recording device: a microphone, or the line-in a real
//cassette deck is plugged into - for the machines that listen to one. The platform's capture
//thread pushes what it hears here as stereo at 44.1KHz; the emulation takes it through an
//AudioInputReader. The device is open only while some reader is: nothing listens otherwise.
class IAudioInputDevice
{
public:
	virtual ~IAudioInputDevice() = default;
	//Starts capturing on a thread of its own, which pushes into the AudioInput; never blocks on
	//the device, so an emulation thread may call it
	virtual void Start() = 0;
	virtual void Stop() = 0;
};

class AudioInput
{
public:
	static constexpr uint32_t SampleRate = 44100;

private:
	//A second of input: the readers keep the delay far shorter (see AudioInputReader)
	static constexpr uint32_t Capacity = SampleRate;

	std::mutex _lock;
	IAudioInputDevice* _device = nullptr;
	uint32_t _users = 0;
	vector<int16_t> _ring = vector<int16_t>(Capacity * 2);
	uint32_t _read = 0;
	uint32_t _count = 0;

	void Clear()
	{
		_read = 0;
		_count = 0;
	}

public:
	//Set by the front end once its capture device exists, and cleared (nullptr) before it goes
	void SetDevice(IAudioInputDevice* device)
	{
		IAudioInputDevice* old;
		bool users;
		{
			std::lock_guard<std::mutex> lock(_lock);
			old = _device;
			_device = device;
			users = _users > 0;
			Clear();
		}
		if(users) {
			if(old) {
				old->Stop();
			}
			if(device) {
				device->Start();
			}
		}
	}

	bool HasDevice()
	{
		std::lock_guard<std::mutex> lock(_lock);
		return _device != nullptr;
	}

	void Acquire()
	{
		IAudioInputDevice* start = nullptr;
		{
			std::lock_guard<std::mutex> lock(_lock);
			if(_users++ == 0) {
				Clear();
				start = _device;
			}
		}
		if(start) {
			start->Start();
		}
	}

	void Release()
	{
		IAudioInputDevice* stop = nullptr;
		{
			std::lock_guard<std::mutex> lock(_lock);
			if(_users > 0 && --_users == 0) {
				stop = _device;
			}
		}
		//Outside the lock: stopping waits for the capture thread, which pushes under it
		if(stop) {
			stop->Stop();
		}
	}

	//From the capture thread; when the readers fall a whole second behind, the oldest goes
	void Push(const int16_t* stereo, uint32_t frames)
	{
		std::lock_guard<std::mutex> lock(_lock);
		if(_users == 0) {
			return;
		}
		for(uint32_t i = 0; i < frames; i++) {
			if(_count == Capacity) {
				_read = (_read + 1) % Capacity;
				_count--;
			}
			uint32_t write = (_read + _count) % Capacity;
			_ring[write * 2] = stereo[i * 2];
			_ring[write * 2 + 1] = stereo[i * 2 + 1];
			_count++;
		}
	}

	uint32_t GetBuffered()
	{
		std::lock_guard<std::mutex> lock(_lock);
		return _count;
	}

	void Skip(uint32_t frames)
	{
		std::lock_guard<std::mutex> lock(_lock);
		frames = std::min(frames, _count);
		_read = (_read + frames) % Capacity;
		_count -= frames;
	}

	//Takes up to the given number of frames; returns how many there were
	uint32_t Pop(int16_t* stereo, uint32_t frames)
	{
		std::lock_guard<std::mutex> lock(_lock);
		frames = std::min(frames, _count);
		for(uint32_t i = 0; i < frames; i++) {
			stereo[i * 2] = _ring[_read * 2];
			stereo[i * 2 + 1] = _ring[_read * 2 + 1];
			_read = (_read + 1) % Capacity;
		}
		_count -= frames;
		return frames;
	}
};
