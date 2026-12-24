#include "xm_player.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace bh2::audio {

static uint16_t RdU16(const std::vector<uint8_t>& d, size_t o) {
    if (o + 2 > d.size()) return 0;
    return static_cast<uint16_t>(d[o] | (d[o + 1] << 8));
}

static uint32_t RdU32(const std::vector<uint8_t>& d, size_t o) {
    if (o + 4 > d.size()) return 0;
    return static_cast<uint32_t>(d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) | (d[o + 3] << 24));
}

void XmPlayer::Unload() {
    m_loaded = false;
    m_order.clear();
    m_patterns.clear();
    m_instruments.clear();
    m_channels.clear();
}

bool XmPlayer::Load(const std::vector<uint8_t>& d) {
    Unload();
    if (d.size() < 80) return false;
    if (std::memcmp(d.data(), "Extended Module: ", 17) != 0) return false;

    uint32_t hdrSize = RdU32(d, 60);
    m_songLen = RdU16(d, 64);
    m_restartPos = RdU16(d, 66);
    m_numChannels = std::clamp<int>(RdU16(d, 68), 1, 64);
    int numPatterns = RdU16(d, 70);
    int numInstruments = RdU16(d, 72);
    uint16_t flags = RdU16(d, 74);
    m_linearFreq = (flags & 1) != 0;
    m_defaultTempo = std::max(1, static_cast<int>(RdU16(d, 76)));
    m_defaultBpm = std::max(32, static_cast<int>(RdU16(d, 78)));

    if (m_songLen <= 0 || m_songLen > 256) m_songLen = 1;
    if (m_restartPos >= m_songLen) m_restartPos = 0;

    m_order.resize(m_songLen);
    for (int i = 0; i < m_songLen; ++i) {
        m_order[i] = (80 + i < static_cast<int>(d.size())) ? d[80 + i] : 0;
    }

    size_t pos = 60 + hdrSize;

    // Parse patterns
    m_patterns.resize(numPatterns);
    for (int p = 0; p < numPatterns && pos + 9 <= d.size(); ++p) {
        uint32_t pHdrLen = RdU32(d, pos);
        int rows = RdU16(d, pos + 5);
        uint16_t packedSz = RdU16(d, pos + 7);
        pos += pHdrLen;

        if (rows <= 0) rows = 64;
        m_patterns[p].rows = rows;
        m_patterns[p].data.assign(static_cast<size_t>(rows) * m_numChannels, Note{});

        size_t endPos = std::min(d.size(), pos + packedSz);
        size_t cur = pos;
        for (int r = 0; r < rows && cur < endPos; ++r) {
            for (int c = 0; c < m_numChannels && cur < endPos; ++c) {
                Note& n = m_patterns[p].data[r * m_numChannels + c];
                uint8_t b = d[cur++];
                if (b & 0x80) {
                    if ((b & 0x01) && cur < endPos) n.note = d[cur++];
                    if ((b & 0x02) && cur < endPos) n.inst = d[cur++];
                    if ((b & 0x04) && cur < endPos) n.vol = d[cur++];
                    if ((b & 0x08) && cur < endPos) n.eff = d[cur++];
                    if ((b & 0x10) && cur < endPos) n.param = d[cur++];
                } else {
                    n.note = b;
                    if (cur < endPos) n.inst = d[cur++];
                    if (cur < endPos) n.vol = d[cur++];
                    if (cur < endPos) n.eff = d[cur++];
                    if (cur < endPos) n.param = d[cur++];
                }
            }
        }
        pos = endPos;
    }

    // Parse instruments
    m_instruments.resize(numInstruments);
    for (int i = 0; i < numInstruments && pos + 29 <= d.size(); ++i) {
        Instrument& ins = m_instruments[i];
        uint32_t iHdrLen = RdU32(d, pos);
        uint16_t numSamp = RdU16(d, pos + 27);
        uint32_t sHdrLen = 40;
        if (numSamp > 0 && pos + 33 <= d.size()) {
            sHdrLen = RdU32(d, pos + 29);
            if (sHdrLen < 40) sHdrLen = 40;
            if (pos + 243 <= d.size()) {
                std::memcpy(ins.sampleMap, d.data() + pos + 33, 96);
                uint8_t numVolPts = std::min<uint8_t>(d[pos + 225], 12);
                ins.volEnv.resize(numVolPts);
                for (int pt = 0; pt < numVolPts; ++pt) {
                    ins.volEnv[pt].tick = RdU16(d, pos + 129 + pt * 4);
                    ins.volEnv[pt].val = RdU16(d, pos + 129 + pt * 4 + 2);
                }
                ins.volSustain = d[pos + 227];
                ins.volLoopStart = d[pos + 228];
                ins.volLoopEnd = d[pos + 229];
                ins.volEnvFlags = d[pos + 233];
                ins.fadeout = RdU16(d, pos + 239);
            }
        }
        pos += iHdrLen;

        ins.samples.resize(numSamp);
        std::vector<uint32_t> sampByteLens(numSamp, 0);
        std::vector<bool> samp16(numSamp, false);
        for (int s = 0; s < numSamp && pos + 40 <= d.size(); ++s) {
            Sample& sm = ins.samples[s];
            uint32_t byteLen = RdU32(d, pos + 0);
            uint32_t loopStartB = RdU32(d, pos + 4);
            uint32_t loopLenB = RdU32(d, pos + 8);
            sm.volume = std::min<uint8_t>(d[pos + 12], 64);
            sm.finetune = static_cast<int8_t>(d[pos + 13]);
            uint8_t type = d[pos + 14];
            sm.loopType = type & 0x03;
            bool is16 = (type & 0x10) != 0;
            sm.panning = d[pos + 15];
            sm.relNote = static_cast<int8_t>(d[pos + 16]);

            sampByteLens[s] = byteLen;
            samp16[s] = is16;
            if (is16) {
                sm.loopStart = loopStartB / 2;
                sm.loopLen = loopLenB / 2;
            } else {
                sm.loopStart = loopStartB;
                sm.loopLen = loopLenB;
            }
            pos += sHdrLen;
        }

        // Decode delta-compressed sample PCM
        for (int s = 0; s < numSamp; ++s) {
            uint32_t blen = sampByteLens[s];
            if (pos + blen > d.size()) blen = static_cast<uint32_t>(d.size() - pos);
            Sample& sm = ins.samples[s];
            if (samp16[s]) {
                uint32_t count = blen / 2;
                sm.pcm.resize(count);
                int16_t acc = 0;
                for (uint32_t k = 0; k < count; ++k) {
                    int16_t delta = static_cast<int16_t>(RdU16(d, pos + k * 2));
                    acc = static_cast<int16_t>(acc + delta);
                    sm.pcm[k] = static_cast<float>(acc) / 32768.0f;
                }
            } else {
                sm.pcm.resize(blen);
                int8_t acc = 0;
                for (uint32_t k = 0; k < blen; ++k) {
                    acc = static_cast<int8_t>(acc + static_cast<int8_t>(d[pos + k]));
                    sm.pcm[k] = static_cast<float>(acc) / 128.0f;
                }
            }
            if (sm.loopLen <= 0 || sm.loopStart >= sm.pcm.size()) {
                sm.loopType = 0;
            } else if (sm.loopStart + sm.loopLen > sm.pcm.size()) {
                sm.loopLen = static_cast<uint32_t>(sm.pcm.size()) - sm.loopStart;
            }
            pos += blen;
        }
    }

    m_channels.assign(m_numChannels, Channel{});
    m_loaded = true;
    Reset();
    return true;
}

void XmPlayer::Reset() {
    m_curOrder = 0;
    m_curRow = 0;
    m_curTick = 0;
    m_tempo = m_defaultTempo;
    m_bpm = m_defaultBpm;
    m_samplesUntilTick = 0;
    m_jumpOrder = -1;
    m_breakRow = -1;
    for (auto& ch : m_channels) ch = Channel{};
}

void XmPlayer::UpdateChannelStep(Channel& ch, int sampleRate) {
    if (ch.period <= 1.0f) ch.period = 1.0f;
    double freq = m_linearFreq
        ? (8363.0 * std::pow(2.0, (4608.0 - static_cast<double>(ch.period)) / 768.0))
        : (8363.0 * 1712.0 / static_cast<double>(ch.period));
    ch.step = freq / static_cast<double>(sampleRate);
}

float XmPlayer::EvalVolEnv(const Instrument& ins, int tick) const {
    if ((ins.volEnvFlags & 1) == 0 || ins.volEnv.empty()) return 1.0f;
    const auto& pts = ins.volEnv;
    if (tick <= pts.front().tick) return static_cast<float>(pts.front().val) / 64.0f;
    for (size_t i = 1; i < pts.size(); ++i) {
        if (tick < pts[i].tick) {
            float t0 = static_cast<float>(pts[i - 1].tick);
            float t1 = static_cast<float>(pts[i].tick);
            float v0 = static_cast<float>(pts[i - 1].val);
            float v1 = static_cast<float>(pts[i].val);
            float frac = (t1 > t0) ? ((static_cast<float>(tick) - t0) / (t1 - t0)) : 0.0f;
            return (v0 + (v1 - v0) * frac) / 64.0f;
        }
    }
    return static_cast<float>(pts.back().val) / 64.0f;
}

void XmPlayer::ProcessRow(int sampleRate) {
    if (m_curOrder >= m_songLen) {
        if (m_looping) m_curOrder = m_restartPos;
        else return;
    }
    int patIdx = m_order[m_curOrder];
    if (patIdx >= static_cast<int>(m_patterns.size())) return;
    const Pattern& pat = m_patterns[patIdx];
    if (m_curRow >= pat.rows) m_curRow = 0;

    m_jumpOrder = -1;
    m_breakRow = -1;

    for (int c = 0; c < m_numChannels; ++c) {
        const Note& n = pat.data[m_curRow * m_numChannels + c];
        Channel& ch = m_channels[c];

        if (n.inst > 0 && n.inst <= static_cast<int>(m_instruments.size())) {
            ch.instIdx = n.inst - 1;
            const auto& ins = m_instruments[ch.instIdx];
            if (ch.sampIdx >= 0 && ch.sampIdx < static_cast<int>(ins.samples.size())) {
                ch.vol = static_cast<float>(ins.samples[ch.sampIdx].volume);
                ch.pan = static_cast<float>(ins.samples[ch.sampIdx].panning) / 255.0f;
            }
            ch.envTick = 0;
            ch.fadeoutVol = 1.0f;
        }

        if (n.note == 97) {
            ch.keyOn = false;
        } else if (n.note >= 1 && n.note <= 96 && ch.instIdx >= 0 && ch.instIdx < static_cast<int>(m_instruments.size())) {
            const auto& ins = m_instruments[ch.instIdx];
            int sIdx = ins.sampleMap[n.note - 1];
            if (sIdx < static_cast<int>(ins.samples.size()) && !ins.samples[sIdx].pcm.empty()) {
                const auto& sm = ins.samples[sIdx];
                float realNote = static_cast<float>(static_cast<int>(n.note) - 1 + static_cast<int>(sm.relNote));
                float per = 7680.0f - realNote * 64.0f - static_cast<float>(sm.finetune) * 0.5f;
                if (n.eff == 3 || n.eff == 5) {
                    ch.targetPeriod = per;
                } else {
                    ch.sampIdx = sIdx;
                    ch.period = per;
                    ch.targetPeriod = per;
                    ch.pos = (n.eff == 9) ? static_cast<double>(n.param) * 256.0 : 0.0;
                    ch.reverse = false;
                    ch.active = true;
                    ch.keyOn = true;
                    ch.envTick = 0;
                    ch.fadeoutVol = 1.0f;
                    if (n.inst > 0) {
                        ch.vol = static_cast<float>(sm.volume);
                        ch.pan = static_cast<float>(sm.panning) / 255.0f;
                    }
                    UpdateChannelStep(ch, sampleRate);
                }
            }
        }

        // Volume column
        if (n.vol >= 0x10 && n.vol <= 0x50) {
            ch.vol = static_cast<float>(n.vol - 0x10);
        } else if (n.vol >= 0xC0 && n.vol <= 0xCF) {
            ch.pan = static_cast<float>(n.vol - 0xC0) / 15.0f;
        }

        // Row-0 effects
        ch.lastEff = n.eff;
        ch.lastParam = n.param;
        switch (n.eff) {
            case 0x03: // Tone portamento
                if (n.param) ch.portaSpeed = n.param;
                break;
            case 0x08: // Panning
                ch.pan = static_cast<float>(n.param) / 255.0f;
                break;
            case 0x0A: // Volume slide memory
                if (n.param) ch.volSlideMem = n.param;
                break;
            case 0x0B: // Position jump
                m_jumpOrder = n.param;
                break;
            case 0x0C: // Set volume
                ch.vol = static_cast<float>(std::min<uint8_t>(n.param, 64));
                break;
            case 0x0D: // Pattern break (BCD)
                m_breakRow = ((n.param >> 4) * 10) + (n.param & 0x0F);
                break;
            case 0x0F: // Set tempo / BPM
                if (n.param > 0) {
                    if (n.param < 32) m_tempo = n.param;
                    else m_bpm = n.param;
                }
                break;
            default:
                break;
        }
    }
}

void XmPlayer::ProcessTick(int sampleRate) {
    if (m_curTick == 0) {
        ProcessRow(sampleRate);
    } else {
        // Per-tick effects
        for (int c = 0; c < m_numChannels; ++c) {
            Channel& ch = m_channels[c];
            if (!ch.active) continue;
            if (ch.lastEff == 0x0A) {
                uint8_t up = ch.volSlideMem >> 4;
                uint8_t dn = ch.volSlideMem & 0x0F;
                ch.vol = std::clamp(ch.vol + static_cast<float>(up) - static_cast<float>(dn), 0.0f, 64.0f);
            } else if (ch.lastEff == 0x01 && ch.lastParam > 0) {
                ch.period = std::max(64.0f, ch.period - static_cast<float>(ch.lastParam) * 4.0f);
                UpdateChannelStep(ch, sampleRate);
            } else if (ch.lastEff == 0x02 && ch.lastParam > 0) {
                ch.period = std::min(12000.0f, ch.period + static_cast<float>(ch.lastParam) * 4.0f);
                UpdateChannelStep(ch, sampleRate);
            } else if (ch.lastEff == 0x03) {
                float step = static_cast<float>(ch.portaSpeed) * 4.0f;
                if (ch.period < ch.targetPeriod) ch.period = std::min(ch.targetPeriod, ch.period + step);
                else if (ch.period > ch.targetPeriod) ch.period = std::max(ch.targetPeriod, ch.period - step);
                UpdateChannelStep(ch, sampleRate);
            }
        }
    }

    // Advance volume envelopes & fadeout
    for (int c = 0; c < m_numChannels; ++c) {
        Channel& ch = m_channels[c];
        if (!ch.active || ch.instIdx < 0 || ch.instIdx >= static_cast<int>(m_instruments.size())) continue;
        const auto& ins = m_instruments[ch.instIdx];
        if (!ch.keyOn) {
            if ((ins.volEnvFlags & 1) == 0) {
                ch.active = false;
            } else if (ins.fadeout > 0) {
                ch.fadeoutVol = std::max(0.0f, ch.fadeoutVol - static_cast<float>(ins.fadeout) / 32768.0f);
                if (ch.fadeoutVol <= 0.0001f) ch.active = false;
            }
        }
        if ((ins.volEnvFlags & 1) != 0 && !ins.volEnv.empty()) {
            bool sustainHold = ch.keyOn && ((ins.volEnvFlags & 2) != 0) &&
                               ins.volSustain < ins.volEnv.size() &&
                               ch.envTick == ins.volEnv[ins.volSustain].tick;
            if (!sustainHold) {
                ch.envTick++;
                if ((ins.volEnvFlags & 4) != 0 &&
                    ins.volLoopEnd < ins.volEnv.size() &&
                    ins.volLoopStart < ins.volEnv.size() &&
                    ch.envTick >= ins.volEnv[ins.volLoopEnd].tick) {
                    ch.envTick = ins.volEnv[ins.volLoopStart].tick;
                }
            }
        }
    }

    m_curTick++;
    if (m_curTick >= m_tempo) {
        m_curTick = 0;
        if (m_jumpOrder >= 0 || m_breakRow >= 0) {
            m_curOrder = (m_jumpOrder >= 0) ? m_jumpOrder : (m_curOrder + 1);
            m_curRow = (m_breakRow >= 0) ? m_breakRow : 0;
        } else {
            m_curRow++;
            int patIdx = (m_curOrder < m_songLen) ? m_order[m_curOrder] : 0;
            int rows = (patIdx < static_cast<int>(m_patterns.size())) ? m_patterns[patIdx].rows : 64;
            if (m_curRow >= rows) {
                m_curRow = 0;
                m_curOrder++;
            }
        }
        if (m_curOrder >= m_songLen) {
            m_curOrder = m_looping ? m_restartPos : m_songLen;
        }
    }
}

void XmPlayer::Mix(float* outLR, int frames, int sampleRate) {
    if (!m_loaded || m_volume <= 0.0001f || frames <= 0) return;

    const float globalGain = m_volume * 0.22f;
    for (int f = 0; f < frames; ++f) {
        if (m_samplesUntilTick <= 0) {
            ProcessTick(sampleRate);
            m_samplesUntilTick = std::max(1, (sampleRate * 5) / (2 * std::max(32, m_bpm)));
        }
        m_samplesUntilTick--;

        float mixL = 0.0f;
        float mixR = 0.0f;
        for (int c = 0; c < m_numChannels; ++c) {
            Channel& ch = m_channels[c];
            if (!ch.active || ch.instIdx < 0 || ch.sampIdx < 0) continue;
            const auto& ins = m_instruments[ch.instIdx];
            const auto& sm = ins.samples[ch.sampIdx];
            if (sm.pcm.empty()) { ch.active = false; continue; }

            size_t idx = static_cast<size_t>(ch.pos);
            if (idx >= sm.pcm.size()) {
                ch.active = false;
                continue;
            }
            size_t idx2 = (idx + 1 < sm.pcm.size()) ? (idx + 1) : idx;
            float frac = static_cast<float>(ch.pos - static_cast<double>(idx));
            float sampleVal = sm.pcm[idx] + (sm.pcm[idx2] - sm.pcm[idx]) * frac;

            float env = EvalVolEnv(ins, ch.envTick);
            float gain = (ch.vol / 64.0f) * env * ch.fadeoutVol * globalGain;
            mixL += sampleVal * gain * (1.0f - ch.pan);
            mixR += sampleVal * gain * ch.pan;

            if (!ch.reverse) {
                ch.pos += ch.step;
                if (sm.loopType == 1 && ch.pos >= static_cast<double>(sm.loopStart + sm.loopLen)) {
                    ch.pos = static_cast<double>(sm.loopStart) +
                             std::fmod(ch.pos - static_cast<double>(sm.loopStart), static_cast<double>(sm.loopLen));
                } else if (sm.loopType == 2 && ch.pos >= static_cast<double>(sm.loopStart + sm.loopLen)) {
                    ch.pos = static_cast<double>(sm.loopStart + sm.loopLen - 1);
                    ch.reverse = true;
                } else if (sm.loopType == 0 && ch.pos >= static_cast<double>(sm.pcm.size())) {
                    ch.active = false;
                }
            } else {
                ch.pos -= ch.step;
                if (ch.pos <= static_cast<double>(sm.loopStart)) {
                    ch.pos = static_cast<double>(sm.loopStart);
                    ch.reverse = false;
                }
            }
        }
        outLR[f * 2 + 0] += mixL;
        outLR[f * 2 + 1] += mixR;
    }
}

} // namespace bh2::audio
