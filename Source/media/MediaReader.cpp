#include "MediaReader.h"

namespace
{
struct Formats : juce::AudioFormatManager
{
    Formats() { registerBasicFormats(); }
};

float peak (const uni::Audio& a)
{
    float top = 0.0f;
    for (auto& c : a.channels)
    {
        const auto range = juce::FloatVectorOperations::findMinAndMax (c.data(), (int) c.size());
        top = std::max ({ top, -range.getStart(), range.getEnd() });
    }
    return top;
}

bool write (juce::AudioFormat& format, std::unique_ptr<juce::OutputStream> stream, const uni::Audio& a, float gain, int quality)
{
    if (stream == nullptr || a.length() == 0) return false;
    std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (stream.get(), a.rate, (unsigned) a.width(), 24, {}, quality));
    if (writer == nullptr) return false;
    stream.release(); // (the writer has it now)
    juce::AudioBuffer<float> buffer (a.width(), a.length());
    for (int c = 0; c < a.width(); ++c) buffer.copyFrom (c, 0, a.channels[(size_t) c].data(), a.length(), gain);
    return writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
}

uni::Audio take (juce::AudioFormatReader& reader, int length)
{
    const int channels = (int) juce::jlimit (1u, 2u, reader.numChannels);
    juce::AudioBuffer<float> buffer (channels, length);
    buffer.clear();
    reader.read (&buffer, 0, length, 0, true, true);
    uni::Audio a { reader.sampleRate, {} };
    for (int c = 0; c < channels; ++c)
    {
        const float* x = buffer.getReadPointer (c);
        a.channels.emplace_back (x, x + length);
        for (auto& s : a.channels.back()) if (! std::isfinite (s)) s = 0.0f;
    }
    return a;
}
} // namespace

MediaReader::Result MediaReader::read (const juce::File& file)
{
    Result r;
    std::unique_ptr<juce::AudioFormatReader> reader (Formats().createReaderFor (file));
    if (reader == nullptr || reader->sampleRate < 4000.0 || reader->sampleRate > 400000.0)
    {
        r.error = file.existsAsFile() ? "Can't open this file. Try a WAV" : "This file is gone";
        return r;
    }
    if (reader->lengthInSamples <= 0)
    {
        r.error = "There's nothing in this file";
        return r;
    }
    r.fileSeconds = (double) reader->lengthInSamples / reader->sampleRate;
    r.audio = take (*reader, (int) std::min ((double) reader->lengthInSamples, maxSeconds * reader->sampleRate));
    if (peak (r.audio) < 1.0e-5f) r.error = "This file is silent";
    return r;
}

bool MediaReader::canRead (const juce::File& file) { return file.existsAsFile() && Formats().findFormatForFileExtension (file.getFileExtension()) != nullptr; }
juce::String MediaReader::wildcard() { return Formats().getWildcardForAllFormats(); }

bool MediaReader::writeWav (const juce::File& file, uni::Audio audio)
{
    juce::TemporaryFile temporary (file);
    juce::WavAudioFormat wav;
    const float top = peak (audio);
    if (! write (wav, temporary.getFile().createOutputStream(), audio, top > 0.98f ? 0.98f / top : 1.0f, 0)) return false;
    return temporary.overwriteTargetFileWithTemporary();
}

juce::MemoryBlock MediaReader::pack (const uni::Audio& audio, float& gain)
{
    // FLAC can't hold anything louder than full scale, so that's scaled, and scaled back afterwards.
    gain = std::max (1.0f, peak (audio) * 1.0001f);
    juce::MemoryBlock block;
    juce::FlacAudioFormat flac;
    if (! write (flac, std::make_unique<juce::MemoryOutputStream> (block, false), audio, 1.0f / gain, 5)) return {};
    return block;
}

uni::Audio MediaReader::unpack (const juce::MemoryBlock& block, float gain)
{
    juce::FlacAudioFormat flac;
    std::unique_ptr<juce::AudioFormatReader> reader (block.isEmpty() ? nullptr : flac.createReaderFor (new juce::MemoryInputStream (block, false), true));
    if (reader == nullptr || reader->lengthInSamples <= 0 || (double) reader->lengthInSamples > (maxSeconds + 1.0) * reader->sampleRate) return {};
    auto audio = take (*reader, (int) reader->lengthInSamples);
    if (gain > 1.0f) for (auto& c : audio.channels) juce::FloatVectorOperations::multiply (c.data(), gain, (int) c.size());
    return audio;
}
