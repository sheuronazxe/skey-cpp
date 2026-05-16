#include <iostream>
#include <string>
#include <vector>
#include <cmath>
#include <algorithm>
#include <numeric>
#include <filesystem>

#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"

#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"
#include "minimp3_ex.h"

#include <onnxruntime_cxx_api.h>
#include "model_data.hpp"

namespace {
    const std::vector<std::string> KEY_MAP = {
        "A Major", "Bb Major", "B Major", "C Major", "C# Major", "D Major",
        "D# Major", "E Major", "F Major", "F# Major", "G Major", "G# Major",
        "B minor", "C minor", "C# minor", "D minor", "D# minor", "E minor",
        "F minor", "F# minor", "G minor", "G# minor", "A minor", "Bb minor"
    };

    const int TARGET_SAMPLE_RATE = 22050;
    const int SEGMENT_DURATION = 15;
    const int SEGMENT_SAMPLES = TARGET_SAMPLE_RATE * SEGMENT_DURATION;
}

struct Audio {
    std::vector<float> data;
    int sample_rate;
};

void normalize(std::vector<float>& samples) {
    float max_val = 0.0f;
    for (float s : samples) max_val = std::max(max_val, std::abs(s));
    if (max_val > 0.0f) for (float& s : samples) s /= max_val;
}

Audio load_audio(const std::string& path) {
    Audio audio;
    std::string ext = std::filesystem::path(path).extension().string();
    for (char& c : ext) c = std::tolower(c);

    if (ext == ".wav") {
        drwav wav;
        if (!drwav_init_file(&wav, path.c_str(), nullptr)) return {};
        auto frames = wav.totalPCMFrameCount;
        std::vector<float> samples(frames * wav.channels);
        auto frames_read = drwav_read_pcm_frames_f32(&wav, frames, samples.data());
        drwav_uninit(&wav);

        audio.sample_rate = wav.sampleRate;
        audio.data.reserve(frames_read);
        for (size_t i = 0; i < frames_read * wav.channels; i += wav.channels) {
            float sum = 0; for (uint32_t c = 0; c < wav.channels; ++c) sum += samples[i + c];
            audio.data.push_back(sum / wav.channels);
        }
    }
    else if (ext == ".mp3") {
        mp3dec_t dec;
        mp3dec_file_info_t info;
        if (mp3dec_load(&dec, path.c_str(), &info, nullptr, nullptr) != 0) return {};

        audio.sample_rate = info.hz;
        audio.data.reserve(info.samples);
        for (uint32_t i = 0; i < info.samples; i += info.channels) {
            float sum = 0; for (uint32_t c = 0; c < info.channels; ++c) sum += info.buffer[i + c] / 32768.0f;
            audio.data.push_back(sum / info.channels);
        }
        free(info.buffer);
    }
    else if (ext == ".flac") {
        drflac* flac = drflac_open_file(path.c_str(), nullptr);
        if (!flac) return {};

        audio.sample_rate = flac->sampleRate;
        uint64_t total_samples = flac->totalPCMFrameCount;
        std::vector<float> samples(total_samples * flac->channels);
        auto frames_read = drflac_read_pcm_frames_f32(flac, total_samples, samples.data());
        drflac_close(flac);

        audio.data.reserve(frames_read);
        for (size_t i = 0; i < frames_read * flac->channels; i += flac->channels) {
            float sum = 0; for (uint32_t c = 0; c < flac->channels; ++c) sum += samples[i + c];
            audio.data.push_back(sum / flac->channels);
        }
    }

    if (!audio.data.empty()) normalize(audio.data);
    return audio;
}

std::vector<float> resample(const std::vector<float>& input, int orig_sr, int target_sr) {
    if (orig_sr == target_sr) return input;
    double ratio = static_cast<double>(target_sr) / orig_sr;
    std::vector<float> output(static_cast<size_t>(input.size() * ratio));
    for (size_t i = 0; i < output.size(); ++i) {
        double src_idx = i / ratio;
        size_t idx1 = static_cast<size_t>(src_idx);
        size_t idx2 = std::min(idx1 + 1, input.size() - 1);
        double frac = src_idx - idx1;
        output[i] = static_cast<float>(input[idx1] * (1.0 - frac) + input[idx2] * frac);
    }
    return output;
}

std::vector<float> extract_segment(const std::vector<float>& audio, size_t start) {
    std::vector<float> segment(SEGMENT_SAMPLES, 0.0f);
    if (start >= audio.size()) return segment;
    size_t available = std::min(static_cast<size_t>(SEGMENT_SAMPLES), audio.size() - start);
    std::copy(audio.begin() + start, audio.begin() + start + available, segment.begin());
    return segment;
}

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: skey <audio.wav|audio.mp3|audio.flac>" << std::endl;
        return 1;
    }

    Audio audio = load_audio(argv[1]);
    if (audio.data.empty()) {
        std::cerr << "Error: could not load audio (supported: .wav, .mp3, .flac)" << std::endl;
        return 1;
    }

    if (audio.sample_rate != TARGET_SAMPLE_RATE) {
        audio.data = resample(audio.data, audio.sample_rate, TARGET_SAMPLE_RATE);
        audio.sample_rate = TARGET_SAMPLE_RATE;
    }

    std::cout << "Loaded: " << argv[1] << std::endl;
    std::cout << "Sample rate: " << audio.sample_rate << " Hz" << std::endl;
    std::cout << "Duration: " << (audio.data.size() / static_cast<double>(audio.sample_rate)) << " s" << std::endl;

    Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "skey");
    Ort::SessionOptions session_options;
    session_options.SetIntraOpNumThreads(4);
    Ort::Session session(env, model_onnx, model_onnx_len, session_options);

    size_t audio_len = audio.data.size();
    if (audio_len < SEGMENT_SAMPLES / 4) {
        std::cerr << "Error: audio too short for analysis (" << audio_len << " samples)" << std::endl;
        return 1;
    }

    size_t total_segments = (audio_len > SEGMENT_SAMPLES) ? 3 : 1;
    std::vector<size_t> start_positions;

    for (size_t i = 0; i < total_segments; ++i) {
        float pos = (i + 0.5f) / total_segments;
        size_t start = (audio_len > SEGMENT_SAMPLES)
            ? static_cast<size_t>((audio_len - SEGMENT_SAMPLES) * pos)
            : 0;
        start_positions.push_back(start);
    }

    std::cout << "Analyzing " << total_segments << " segment(s)..." << std::endl;

    std::vector<float> avg_probs(24, 0.0f);
    auto memory_info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const char* input_names[] = {"audio"};
    const char* output_names[] = {"key_logits"};

    for (size_t idx = 0; idx < start_positions.size(); ++idx) {
        auto segment = extract_segment(audio.data, start_positions[idx]);
        std::vector<int64_t> input_shape = {1, 1, SEGMENT_SAMPLES};

        Ort::Value input_tensor = Ort::Value::CreateTensor<float>(
            memory_info, segment.data(), segment.size(), input_shape.data(), input_shape.size());

        auto output_tensors = session.Run(Ort::RunOptions{nullptr}, input_names, &input_tensor, 1, output_names, 1);
        float* output_data = output_tensors[0].GetTensorMutableData<float>();

        for (int j = 0; j < 24; ++j) avg_probs[j] += output_data[j];
        std::cout << "  Segment " << (idx + 1) << ": start=" << (start_positions[idx] / 22050.0) << "s" << std::endl;
    }

    for (float& p : avg_probs) p /= total_segments;

    int best_key = 0;
    float best_prob = avg_probs[0];
    for (int i = 1; i < 24; ++i) {
        if (avg_probs[i] > best_prob) { best_prob = avg_probs[i]; best_key = i; }
    }

    std::cout << "\nKey: " << KEY_MAP[best_key] << std::endl;
    std::cout << "Confidence: " << (best_prob * 100.0f) << "%" << std::endl;

    std::vector<int> indices(24);
    std::iota(indices.begin(), indices.end(), 0);
    std::sort(indices.begin(), indices.end(), [&](int a, int b) { return avg_probs[a] > avg_probs[b]; });

    std::cout << "\nTop 3:" << std::endl;
    for (int i = 0; i < 3; ++i)
        std::cout << "  " << KEY_MAP[indices[i]] << ": " << (avg_probs[indices[i]] * 100.0f) << "%" << std::endl;

    return 0;
}