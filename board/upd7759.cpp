// SPDX-License-Identifier: BSD-3-Clause
// Ported from MAME's upd7759.cpp (Juergen Buchmueller, Mike Balfour, Howie Cohen, Olivier Galibert, Aaron Giles;
// BSD-3-Clause): see upd7759.h.
#include "upd7759.h"

namespace s16 {

static const int kStep[16][16] = {
    {0, 0, 1, 2, 3, 5, 7, 10, 0, 0, -1, -2, -3, -5, -7, -10},
    {0, 1, 2, 3, 4, 6, 8, 13, 0, -1, -2, -3, -4, -6, -8, -13},
    {0, 1, 2, 4, 5, 7, 10, 15, 0, -1, -2, -4, -5, -7, -10, -15},
    {0, 1, 3, 4, 6, 9, 13, 19, 0, -1, -3, -4, -6, -9, -13, -19},
    {0, 2, 3, 5, 8, 11, 15, 23, 0, -2, -3, -5, -8, -11, -15, -23},
    {0, 2, 4, 7, 10, 14, 19, 29, 0, -2, -4, -7, -10, -14, -19, -29},
    {0, 3, 5, 8, 12, 16, 22, 33, 0, -3, -5, -8, -12, -16, -22, -33},
    {1, 4, 7, 10, 15, 20, 29, 43, -1, -4, -7, -10, -15, -20, -29, -43},
    {1, 4, 8, 13, 18, 25, 35, 53, -1, -4, -8, -13, -18, -25, -35, -53},
    {1, 6, 10, 16, 22, 31, 43, 64, -1, -6, -10, -16, -22, -31, -43, -64},
    {2, 7, 12, 19, 27, 37, 51, 76, -2, -7, -12, -19, -27, -37, -51, -76},
    {2, 9, 16, 24, 34, 46, 64, 96, -2, -9, -16, -24, -34, -46, -64, -96},
    {3, 11, 19, 29, 41, 57, 79, 117, -3, -11, -19, -29, -41, -57, -79, -117},
    {4, 13, 24, 36, 50, 69, 96, 143, -4, -13, -24, -36, -50, -69, -96, -143},
    {4, 16, 29, 44, 62, 85, 118, 175, -4, -16, -29, -44, -62, -85, -118, -175},
    {6, 20, 36, 54, 76, 104, 144, 214, -6, -20, -36, -54, -76, -104, -144, -214},
};
static const int kStateTable[16] = {-1, -1, 0, 0, 1, 2, 2, 3, -1, -1, 0, 0, 1, 2, 2, 3};
static constexpr int kSampleOffsetShift = 1; // (the uPD7759's)

void Upd7759::DeviceReset() {
    m_state = kIdle;
    m_clocksLeft = 0;
    m_nibblesLeft = 0;
    m_repeatCount = 0;
    m_postDrqState = kIdle;
    m_postDrqClocks = 0;
    m_reqSample = m_lastSample = m_blockHeader = m_sampleRate = m_firstValidHeader = 0;
    m_offset = m_repeatOffset = 0;
    m_adpcmState = 0;
    m_adpcmData = 0;
    m_sample = 0;
    m_slave = false;
    m_timerOn = false;
    m_drq = false;
}

void Upd7759::Reset() {
    m_fifoIn = 0;
    m_reset = true;
    m_md = true;
    DeviceReset();
}

void Upd7759::SetReset(bool high) {
    const bool old = m_reset;
    m_reset = high;
    if (old && !m_reset) {
        DeviceReset();
    }
}

void Upd7759::SetMd(bool high) {
    const bool old = m_md;
    m_md = high;
    if (m_state == kIdle && m_reset) {
        if (old && !m_md) {
            m_slave = true;
            m_state = kStart;
            m_clocksLeft = 0;
            m_timerOn = true; // (at once)
        } else if (!old && m_md) {
            m_slave = false;
        }
    }
}

void Upd7759::UpdateAdpcm(int data) {
    m_sample = static_cast<int16_t>(m_sample + kStep[m_adpcmState][data]);
    m_adpcmState = static_cast<int8_t>(m_adpcmState + kStateTable[data]);
    if (m_adpcmState < 0) {
        m_adpcmState = 0;
    } else if (m_adpcmState > 15) {
        m_adpcmState = 15;
    }
}

// MAME's advance_state, for slave mode: every byte comes from the data port
void Upd7759::AdvanceState() {
    switch (m_state) {
    case kIdle: m_clocksLeft = 4; break;
    case kDropDrq:
        m_drq = false;
        m_clocksLeft = m_postDrqClocks;
        m_state = m_postDrqState;
        break;
    case kStart:
        m_reqSample = m_slave ? 0x10 : m_fifoIn;
        m_clocksLeft = 70;
        m_state = kFirstReq;
        break;
    case kFirstReq:
        m_drq = true;
        m_clocksLeft = 44;
        m_state = kLastSample;
        break;
    case kLastSample:
        m_lastSample = m_fifoIn;
        m_drq = true;
        m_clocksLeft = 28;
        m_state = m_reqSample > m_lastSample ? kIdle : kDummy1;
        break;
    case kDummy1:
        m_drq = true;
        m_clocksLeft = 32;
        m_state = kAddrMsb;
        break;
    case kAddrMsb:
        m_offset = static_cast<uint32_t>(m_fifoIn) << (8 + kSampleOffsetShift);
        m_drq = true;
        m_clocksLeft = 44;
        m_state = kAddrLsb;
        break;
    case kAddrLsb:
        m_offset |= static_cast<uint32_t>(m_fifoIn) << kSampleOffsetShift;
        m_drq = true;
        m_clocksLeft = 36;
        m_state = kDummy2;
        break;
    case kDummy2:
        m_offset++;
        m_firstValidHeader = 0;
        m_drq = true;
        m_clocksLeft = 36;
        m_state = kBlockHeader;
        break;
    case kBlockHeader:
        if (m_repeatCount) {
            m_repeatCount--;
            m_offset = m_repeatOffset;
        }
        m_blockHeader = m_fifoIn; // (the offset moves on only in stand-alone mode, which reads its own ROM)
        m_drq = true;
        switch (m_blockHeader & 0xC0) {
        case 0x00: // silence
            m_clocksLeft = 1024 * ((m_blockHeader & 0x3F) + 1);
            m_state = (m_blockHeader == 0 && m_firstValidHeader) ? kIdle : kBlockHeader;
            m_sample = 0;
            m_adpcmState = 0;
            break;
        case 0x40: // 256 nibbles
            m_sampleRate = static_cast<uint8_t>((m_blockHeader & 0x3F) + 1);
            m_nibblesLeft = 256;
            m_clocksLeft = 36;
            m_state = kNibbleMsn;
            break;
        case 0x80: // n nibbles
            m_sampleRate = static_cast<uint8_t>((m_blockHeader & 0x3F) + 1);
            m_clocksLeft = 36;
            m_state = kNibbleCount;
            break;
        case 0xC0: // a repeat
            m_repeatCount = static_cast<uint8_t>((m_blockHeader & 7) + 1);
            m_repeatOffset = m_offset;
            m_clocksLeft = 36;
            m_state = kBlockHeader;
            break;
        }
        if (m_blockHeader != 0) {
            m_firstValidHeader = 1;
        }
        break;
    case kNibbleCount:
        m_nibblesLeft = static_cast<uint16_t>(m_fifoIn + 1);
        m_drq = true;
        m_clocksLeft = 36;
        m_state = kNibbleMsn;
        break;
    case kNibbleMsn:
        m_adpcmData = m_fifoIn;
        UpdateAdpcm(m_adpcmData >> 4);
        m_drq = true;
        m_clocksLeft = m_sampleRate * 4;
        m_state = --m_nibblesLeft == 0 ? kBlockHeader : kNibbleLsn;
        break;
    case kNibbleLsn:
        UpdateAdpcm(m_adpcmData & 15);
        m_clocksLeft = m_sampleRate * 4;
        m_state = --m_nibblesLeft == 0 ? kBlockHeader : kNibbleMsn;
        break;
    }
    if (m_drq) {
        m_postDrqState = m_state;
        m_postDrqClocks = m_clocksLeft - 21;
        m_state = kDropDrq;
        m_clocksLeft = 21;
    }
}

// MAME's drq_update: one step, then the timer set again unless the chip stays idle
bool Upd7759::Advance() {
    const bool oldDrq = m_drq;
    const int8_t oldState = m_state;
    AdvanceState();
    m_timerOn = m_state != kIdle || oldState != kIdle;
    return !oldDrq && m_drq;
}

} // namespace s16
