#include "Common.h"
#include "WasapiCapture.h"
#include "Core/Shared/MessageManager.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <ksmedia.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

void WasapiCapture::Start()
{
	if(_run) {
		return;
	}
	if(_thread.joinable()) {
		_thread.join();
	}
	_run = true;
	_thread = std::thread([this]() { Capture(); });
}

void WasapiCapture::Stop()
{
	_run = false;
	if(_thread.joinable()) {
		_thread.join();
	}
}

void WasapiCapture::Capture()
{
	CoInitializeEx(nullptr, COINIT_MULTITHREADED);

	auto fail = [](const char* step, HRESULT hr) {
		std::stringstream ss;
		ss << "[Audio input] " << step << " failed (0x" << std::hex << (uint32_t)hr << ")";
		if(hr == E_ACCESSDENIED) {
			ss << " - microphone access is off in Windows' privacy settings";
		}
		MessageManager::Log(ss.str());
	};

	ComPtr<IMMDeviceEnumerator> enumerator;
	ComPtr<IMMDevice> device;
	ComPtr<IAudioClient> client;
	ComPtr<IAudioCaptureClient> capture;
	WAVEFORMATEX* format = nullptr;
	HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
	if(FAILED(hr)) {
		fail("Creating the device enumerator", hr);
	} else if(FAILED(hr = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device))) {
		MessageManager::DisplayMessage("Audio input", "No recording device (microphone or line-in) found.");
	} else if(FAILED(hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)client.GetAddressOf()))) {
		fail("Opening the recording device", hr);
	} else if(FAILED(hr = client->GetMixFormat(&format))) {
		fail("Reading the recording format", hr);
	} else if(FAILED(hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, format, nullptr))) {
		fail("Starting the recording device", hr);
	} else if(FAILED(hr = client->GetService(IID_PPV_ARGS(&capture)))) {
		fail("Opening the capture stream", hr);
	} else if(FAILED(hr = client->Start())) {
		fail("Starting the capture", hr);
	} else {
		bool isFloat = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
		if(format->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
			isFloat = ((WAVEFORMATEXTENSIBLE*)format)->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
		}
		uint32_t channels = format->nChannels;
		uint32_t bytes = format->wBitsPerSample / 8;
		uint32_t rate = format->nSamplesPerSec;
		MessageManager::Log("[Audio input] Capturing at " + std::to_string(rate) + " Hz, " + std::to_string(channels) + " channel(s)");

		auto sample = [&](const uint8_t* p) -> int32_t {
			if(isFloat && bytes == 4) {
				float f;
				memcpy(&f, p, 4);
				return (int32_t)std::clamp(f * 32767.0f, -32768.0f, 32767.0f);
			}
			switch(bytes) {
				case 2: return *(const int16_t*)p;
				case 3: return (int32_t)((uint32_t)p[1] | ((uint32_t)p[2] << 8) | (p[2] & 0x80 ? 0xFFFF0000u : 0));
				case 4: return *(const int32_t*)p >> 16;
				default: return 0;
			}
		};

		//Resampled to the AudioInput's rate by linear interpolation across the device's frames
		int32_t lastLeft = 0, lastRight = 0;
		uint64_t inFrame = 0;
		uint64_t outFrame = 0;
		vector<int16_t> out;
		while(_run) {
			Sleep(5);
			UINT32 packet = 0;
			while(_run && SUCCEEDED(capture->GetNextPacketSize(&packet)) && packet > 0) {
				BYTE* data;
				UINT32 frames;
				DWORD flags;
				if(FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) {
					break;
				}
				out.clear();
				for(UINT32 i = 0; i < frames; i++, inFrame++) {
					int32_t left = 0, right = 0;
					if(!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
						const uint8_t* p = data + (size_t)i * channels * bytes;
						left = sample(p);
						right = channels > 1 ? sample(p + bytes) : left;
					}
					if(inFrame > 0) {
						while(outFrame * rate < inFrame * AudioInput::SampleRate) {
							int64_t into = (int64_t)(outFrame * rate - (inFrame - 1) * AudioInput::SampleRate);
							out.push_back((int16_t)(lastLeft + (left - lastLeft) * into / AudioInput::SampleRate));
							out.push_back((int16_t)(lastRight + (right - lastRight) * into / AudioInput::SampleRate));
							outFrame++;
						}
					}
					lastLeft = left;
					lastRight = right;
				}
				capture->ReleaseBuffer(frames);
				if(!out.empty()) {
					_input->Push(out.data(), (uint32_t)(out.size() / 2));
				}
			}
		}
		client->Stop();
	}

	if(format) {
		CoTaskMemFree(format);
	}
	capture.Reset();
	client.Reset();
	device.Reset();
	enumerator.Reset();
	CoUninitialize();
	_run = false;
}
