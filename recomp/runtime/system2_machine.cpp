#include "system2_machine.hpp"

#include <algorithm>

namespace qilin::sys2 {

namespace {

// Main-CPU byte lanes: the T-11 is little-endian, so an even byte is the low lane.
constexpr std::uint16_t low_lane = 0x00ff;

std::uint16_t combine(std::uint16_t old_value, std::uint16_t data, std::uint16_t mask) {
    return static_cast<std::uint16_t>((old_value & ~mask) | (data & mask));
}

} // namespace

void Pokey::advance(std::int64_t time) const noexcept {
    if (time > clock_time_) {
        if (written[15] & 3) {
            const auto elapsed = static_cast<std::uint64_t>(time - clock_time_);
            p9_ = static_cast<unsigned>((p9_ + elapsed) % 511);
            p17_ = static_cast<unsigned>((p17_ + elapsed) % 131071);
            const auto clocks = pot_clock_ + elapsed;
            pot_clock_ = static_cast<unsigned>(clocks % 114);
            if (pot_count_ < 228) {
                const auto ticks = (written[15] & 4) ? elapsed : clocks / 114;
                pot_count_ += static_cast<unsigned>(std::min<std::uint64_t>(ticks, 228 - pot_count_));
                if (pot_count_ == 228) allpot_ = 0xff;
            }
        }
        clock_time_ = time;
    }
}
void Pokey::write(unsigned offset, std::uint8_t value, std::int64_t time) noexcept {
    advance(time);
    offset &= 15;
    if (offset == 11 && (written[15] & 3)) reset_pots(time);
    if (offset == 15 && written[offset] != value && !(value & 3)) p9_ = p17_ = pot_clock_ = 0;
    written[offset] = value;
}

void Pokey::reset_pots(std::int64_t time) noexcept {
    advance(time);
    pot_count_ = 0;
    allpot_ = 0;
}

std::uint8_t Pokey::read(unsigned offset, std::uint8_t allpot, std::int64_t sound_time) const noexcept {
    advance(sound_time);
    offset &= 15;
    if (offset < 8) {
        // Neither POKEY has analog pots on System 2. An unconnected input
        // reaches the end of the conversion at 228.
        return static_cast<std::uint8_t>((allpot_ & (1u << offset)) ? 228 : pot_count_);
    }
    switch (offset) {
    case 0x08:   // ALLPOT: System 2 wires the DIP switches here
        if (written[15] & 3) allpot_ = allpot;
        return allpot_;
    case 0x09: return 0x09;  // KBCODE: no keyboard is wired.
    case 0x0a: {
        // MAME 0.264 pokey.cpp: RANDOM reads the low byte of poly9 or
        // bits 8..15 of poly17. Counters advance at the chip clock only
        // while SKCTL's low two bits are nonzero.
        struct RandomTables {
            std::array<std::uint8_t, 511> p9{};
            std::array<std::uint8_t, 131071> p17{};
            RandomTables() {
                std::uint32_t state = 511;
                for (auto& value : p9) {
                    state = (state >> 1) | (((state ^ (state >> 5)) & 1) << 8);
                    value = static_cast<std::uint8_t>(state);
                }
                state = 131071;
                for (auto& value : p17) {
                    const auto bit7 = ((state >> 8) ^ (state >> 13)) & 1;
                    const auto bit16 = state & 1;
                    state = ((state >> 1) & 0xff7f) | (bit7 << 7) | (bit16 << 16);
                    value = static_cast<std::uint8_t>(state >> 8);
                }
            }
        };
        static const RandomTables tables;
        return written[8] & 0x80 ? tables.p9[p9_] : tables.p17[p17_];
    }
    case 0x0d: return 0;     // SERIN: no serial data has been received.
    case 0x0e: return 0xF7;  // IRQST: serial output complete is asserted while idle (active low).
    default: return 0xFF;     // SKSTAT has no activity, and unimplemented read ports drive high.
    }
}

Machine::Machine(std::span<const std::uint8_t> main_rom, std::span<const std::uint8_t> sound_rom)
    : main_rom_(main_rom), sound_rom_(sound_rom) {
    eeprom_.fill(0xff);   // MAME's default EEPROM contents, without a saved one
    speech_.on_sample = [this](std::int16_t value, std::int64_t at) {
        if (sound_sink) sound_sink->speech_sample(value, at);
    };
    reset();
}

void Machine::reset() {
    speech_.reset(main_time);   // MAME resets every device with the machine
    for (auto& pokey : pokey_) pokey.reset_pots(sound_cycles_at(main_time));
    video_.reset_slapstic();
    soundlatch_.pending = mainlatch_.pending = false;   // generic_latch_8's reset
    interrupt_enable_ = 0;
    pending_enable_ = -1;
    scanline_int_ = video_int_ = false;
    p2portwr_ = p2portrd_ = false;
    watchdog_expired_ = false;
    sound_reset_w(1);
    watchdog_deadline_ = main_time + watchdog_period;
}

// ---- Main CPU -------------------------------------------------------------

std::uint16_t Machine::main_read_io(std::uint16_t address) {
    auto input = [&](std::uint16_t value) {
        if (input_trace) input_trace(address, value, main_time);
        return value;
    };
    switch (area(address)) {
    case Area::ram:
        return static_cast<std::uint16_t>(main_ram_[address] | (main_ram_[address + 1u] << 8));
    case Area::palette:
        return palette_.read_word(address);
    case Area::adc:
        // The ADC0809's result, on the low lane; nothing drives the high one.
        if (mame) return input(static_cast<std::uint16_t>(0xff00 | mame->adc_read()));
        advance_adc(main_time);
        return input(static_cast<std::uint16_t>(0xff00 | adc_result_));
    case Area::in0_watchdog:
        return input(static_cast<std::uint16_t>((inputs.in0 & ~0x0030) | (mainlatch_.pending ? 0x0010 : 0) |
                                          (soundlatch_.pending ? 0x0020 : 0)));
    case Area::sound_reply:
        // sound_r: reading the sound CPU's reply clears CP1 and the latch.
        p2portwr_ = false;
        if (mame) mame->update_interrupts();
        mainlatch_.pending = false;
        ++counters.sound_reply_reads;
        if (log) log->push_back({'r', mainlatch_.data, main_time});
        return static_cast<std::uint16_t>(0xff00 | mainlatch_.data);
    case Area::video:
        return video_.read_window(address);
    default:
        return 0xffff;   // write-only registers and unmapped space read high
    }
}

void Machine::main_write16(std::uint16_t address, std::uint16_t value) {
    main_write(static_cast<std::uint16_t>(address & 0xfffe), value, 0xffff);
}

void Machine::main_write8(std::uint16_t address, std::uint8_t value) {
    const bool high = (address & 1) != 0;
    main_write(static_cast<std::uint16_t>(address & 0xfffe), static_cast<std::uint16_t>(high ? value << 8 : value),
               high ? 0xff00 : low_lane);
}

void Machine::main_write(std::uint16_t address, std::uint16_t data, std::uint16_t mask) {
    video_.observe(address);
    const bool low = (mask & low_lane) != 0;   // MAME's 8-bit handlers at even addresses see only this lane
    switch (area(address)) {
    case Area::ram: {
        const auto word = combine(static_cast<std::uint16_t>(main_ram_[address] | (main_ram_[address + 1u] << 8)), data, mask);
        main_ram_[address] = static_cast<std::uint8_t>(word);
        main_ram_[address + 1u] = static_cast<std::uint8_t>(word >> 8);
        break;
    }
    case Area::palette:
        palette_.write_word(address, combine(palette_.read_word(address), data, mask));
        break;
    case Area::adc:
        bank_[(address >> 1) & 1] = select_rom_bank(data);
        break;
    case Area::adc_start:
        if (low && mame) {
            mame->adc_start((address >> 1) & 7);
        } else if (low) {
            advance_adc(main_time);
            adc_channel_ = static_cast<std::uint8_t>((address >> 1) & 7);
            adc_phase_ = 1;
            next_adc_event_ = main_time + 16;  // 10 MHz / 625 kHz
        }
        break;
    case Area::int0_ack:
        if (low) {
            p2portrd_ = false;
            if (mame) mame->update_interrupts();
        }
        break;
    case Area::sound_reset:
        if (low) {
            if (sync_sound && !mame) sync_sound();
            sound_reset_w(static_cast<std::uint8_t>(data));
        }
        break;
    case Area::scanline_ack:
        if (low) {
            scanline_int_ = false;
            if (mame) mame->update_interrupts();
        }
        break;
    case Area::video_ack:
        if (low) {
            video_int_ = false;
            if (mame) mame->update_interrupts();
        }
        break;
    case Area::int_enable:
        if (low && mame)
            mame->int_enable_w(static_cast<std::uint8_t>(data));
        else if (low)
            pending_enable_ = data & 0xff;
        break;
    case Area::sound_command:
        if (low) {
            ++counters.sound_commands;
            if (log) log->push_back({'C', static_cast<std::uint8_t>(data), main_time});
            if (mame) {
                mame->soundlatch_w(static_cast<std::uint8_t>(data));
                break;
            }
            if (sync_sound) sync_sound();
            if (!soundlatch_.pending) ++nmi_edges_;
            soundlatch_ = {static_cast<std::uint8_t>(data), true};
        }
        break;
    case Area::xscroll: {
        const auto value = combine(xscroll_, data, mask);
        if (video_sink && value != xscroll_) video_sink->draw_through(*this, vpos());
        xscroll_ = value;
        break;
    }
    case Area::yscroll: {
        const auto value = combine(yscroll_, data, mask);
        if (video_sink && value != yscroll_) video_sink->draw_through(*this, vpos());
        yscroll_ = value;
        if ((yscroll_ & 0x10) && mame) {
            mame->yscroll_reset(yscroll_ >> 6);
        } else if (yscroll_ & 0x10) {
            pending_scroll_y_ = yscroll_ >> 6;
        } else {
            playfield_scroll_y_ = (yscroll_ >> 6) - vpos();
        }
        break;
    }
    case Area::in0_watchdog:
        if (low) {
            watchdog_deadline_ = main_time + watchdog_period;
            ++counters.watchdog_strobes;
            if (mame) mame->watchdog_reset();
        }
        break;
    case Area::video:
        // Motion object 0's link word: the start of the list.
        if (video_sink && video_.bank() == 0 && (address & 0x1fff) == 0x1806) video_sink->draw_through(*this, vpos());
        video_.write_window(address, combine(video_.read_window(address), data, mask));
        break;
    default:
        break;   // ROM, the reply latch and unmapped space ignore writes
    }
}

void Machine::sound_reset_w(std::uint8_t data) {
    const bool reset = (data & 1) != 0;
    if (reset && !sound_reset_) {
        ++counters.sound_resets;
        ++reset_pulses_;
    }
    if (!reset && sound_reset_) {
        nmi_edges_at_release_ = nmi_edges_;
        // MAME's interface_post_reset: the 6502's periodic interrupt starts again from the release.
        next_sound_irq_ = main_time + sound_irq_period;
    }
    if (log && reset != sound_reset_) log->push_back({'S', static_cast<std::uint8_t>(reset), main_time});
    sound_reset_ = reset;
    if (mame) mame->sound_reset_line(reset);
    // sndrst_6502_w(0), coincount_w(0), switch_6502_w(0)
    sndrst_w(false, sound_cycles_at(main_time));
    coin_counters_ = 0;
    switch_w(0, main_time);
}

void Machine::switch_w(std::uint8_t value, std::int64_t at_main_time) {
    switch_bits_ = value;
    speech_.set_divider(16 - (12 | ((value >> 5) & 1)), at_main_time);
}

void Machine::sndrst_w(bool state, std::int64_t at_sound_time) {
    if (state == sndrst_state_) return;
    sndrst_state_ = state;
    ym_running_ = state;
    if (sound_sink) sound_sink->ym_reset(state, at_sound_time);
    if (mame) mame->ym_reset_line(state);
    if (state) {   // 0 -> 1: the TMS5220 reset and mixer_w(0)
        speech_.reset(mame ? mame->speech_time() : main_cycles_at(at_sound_time));
        mixer_ = 0;
        if (sound_sink) sound_sink->mixer_write(0, at_sound_time);
    }
}

std::uint8_t Machine::main_cp_lines() const noexcept {
    if (mame) return mame_cp_state_;
    return static_cast<std::uint8_t>((p2portrd_ ? 1 : 0) | (p2portwr_ ? 2 : 0) | (scanline_int_ ? 4 : 0) | (video_int_ ? 8 : 0));
}

// ---- Sound CPU ------------------------------------------------------------

std::uint8_t Machine::sound_read_io(std::uint16_t address) {
    const std::uint8_t value = sound_read_chips(address);
    if (io_trace && (address & 0x1fffu) >= 0x1800) io_trace('r', address, value, sound_time);
    return value;
}

std::uint8_t Machine::sound_read_chips(std::uint16_t address) {
    const unsigned m = address & 0x1fffu;   // 0x2000-0x3FFF mirrors everything below
    if (m < 0x1800) return eeprom_[m & 0x1ffu];
    const unsigned r = m & 0x7fu;
    switch (r >> 4) {
    case 0: return mame ? mame->pokey_read(0, r & 15) : pokey_[0].read(r, inputs.dsw0, sound_time);
    case 1: return inputs.leta[r & 3];
    case 3: return mame ? mame->pokey_read(1, r & 15) : pokey_[1].read(r, inputs.dsw1, sound_time);
    case 4:   // IN1. Bit 3 is unused and active high in atarisy2.cpp's port 1840: it reads 0.
        return static_cast<std::uint8_t>((inputs.in1 & 0xf0) | (soundlatch_.pending ? 0x01 : 0) | (mainlatch_.pending ? 0x02 : 0) |
                                         (speech_.not_ready(mame ? mame->speech_time() : main_cycles_at(sound_time)) ? 0x04 : 0));
    case 5:   // YM2151: the odd port reports status, the even port reads high
        if (!(r & 1)) return 0xff;
        return (mame ? mame->ym_busy() : sound_time < ym_busy_until_) ? 0x80 : 0x00;
    case 6:   // sound_6502_r: the main CPU's command; clocks CP0 and drops the NMI
        p2portrd_ = (interrupt_enable_ & 1) != 0;
        if (mame) {
            mame->update_interrupts();
            mame->soundlatch_read();
        }
        soundlatch_.pending = false;
        ++counters.sound_command_reads;
        if (log) log->push_back({'c', soundlatch_.data, main_time});
        return soundlatch_.data;
    default:
        return 0x00;   // unmapped, and the write-only registers at 0x1870-0x187F
    }
}

void Machine::sound_write(std::uint16_t address, std::uint8_t value) {
    if (address >= 0x4000) return;
    const unsigned m = address & 0x1fffu;
    if (io_trace && m >= 0x1800) io_trace('w', address, value, sound_time);
    if (m < 0x1000) {
        sound_ram_[m] = value;
        return;
    }
    if (m < 0x1800) {
        eeprom_[m & 0x1ffu] = value;
        ++counters.eeprom_writes;
        return;
    }
    const unsigned r = m & 0x7fu;
    switch (r >> 4) {
    case 0:
    case 3:
        if (mame) {
            mame->pokey_write(static_cast<int>(r >> 5), r & 15, value);
            return;
        }
        pokey_[r >> 5].write(r & 15, value, sound_time);
        if (sound_sink) sound_sink->pokey_write(static_cast<int>(r >> 5), r & 15, value, sound_time);
        return;
    case 5:
        if (!ym_running_) return;
        if (sound_sink) sound_sink->ym_write((r & 1) != 0, value, sound_time);
        if (r & 1) {
            ym_registers_[ym_address_] = value;
            ym_busy_until_ = sound_time + 32;   // 64 YM clocks at 3.58 MHz
            if (mame) mame->ym_data_written();
        } else {
            ym_address_ = value;
        }
        return;
    case 7:
        switch (r & 0x0e) {
        case 0x0:   // the TMS5220's data latch
            tms_data_ = value;
            speech_.data_w(value, mame ? mame->speech_time() : main_cycles_at(sound_time));
            return;
        case 0x2:   // /WS: 0x1872 high, 0x1873 low (MAME's tms5220_strobe_w)
            if (r & 1) ++counters.speech_bytes;
            speech_.wsq_w(1 - static_cast<int>(r & 1), mame ? mame->speech_time() : main_cycles_at(sound_time));
            return;
        case 0x4:           // sound_6502_w: the reply; clocks CP1
            p2portwr_ = (interrupt_enable_ & 2) != 0;
            ++counters.sound_replies;
            if (log) log->push_back({'R', value, main_time});
            if (mame) {
                mame->update_interrupts();
                mame->mainlatch_w(value);
                return;
            }
            mainlatch_ = {value, true};
            return;
        case 0x6: coin_counters_ = value; return;
        case 0x8:
            if (log) log->push_back({'A', 0, main_time});
            if (mame) {
                mame->sound_irq_ack();
                return;
            }
            sound_irq_ = false;
            return;
        case 0xa:
            mixer_ = value;
            if (sound_sink) sound_sink->mixer_write(value, sound_time);
            return;
        case 0xc: switch_w(value, mame ? mame->speech_time() : main_cycles_at(sound_time)); return;
        case 0xe:
            sndrst_w((value & 1) != 0, sound_time);
            return;
        default: return;
        }
    default:
        return;   // read-only ports
    }
}

// ---- Events ---------------------------------------------------------------

std::int64_t Machine::next_event() const noexcept {
    return std::min({next_scanline_event_, next_sound_irq_, watchdog_deadline_, next_adc_event_});
}

void Machine::advance_adc(std::int64_t now) {
    while (adc_phase_ && next_adc_event_ <= now) {
        if (adc_phase_ == 1) {
            adc_phase_ = 2;
            next_adc_event_ += 16;
        } else {
            // MAME samples the SAR both at the start and end of conversion.
            // Unconnected channels 4..7 read high, rather than aliasing 0..3.
            adc_result_ = adc_channel_ < inputs.adc.size() ? inputs.adc[adc_channel_] : 0xff;
            if (adc_phase_ == 2) {
                adc_phase_ = 3;
                next_adc_event_ += 64 * 16;
            } else {
                adc_phase_ = 0;
                next_adc_event_ = std::numeric_limits<std::int64_t>::max();
            }
        }
    }
}

void Machine::apply_pending_enable() {
    if (pending_enable_ >= 0) {
        if (log && interrupt_enable_ != pending_enable_) log->push_back({'E', static_cast<std::uint8_t>(pending_enable_), main_time});
        interrupt_enable_ = static_cast<std::uint8_t>(pending_enable_);
        pending_enable_ = -1;
    }
}

void Machine::run_events(std::int64_t now) {
    apply_pending_enable();
    for (;;) {
        const auto t = next_event();
        if (t > now) break;
        if (t == next_adc_event_) {
            advance_adc(t);
        } else if (t == next_scanline_event_) {
            const auto line = static_cast<unsigned>(((t + cycles_per_frame - raster_origin) % cycles_per_frame) / cycles_per_scanline);
            scanline_int_ = (interrupt_enable_ & 4) != 0;   // the 32V interrupt, every 64 lines
            speech_.advance(t);   // keeps the speech samples coming between accesses
            // MAME's motion objects force a partial update every 64 lines
            // (atarimo.cpp force_update: at lines 64, 128 ... 320, drawn
            // through the line before), so each band shows the sprite list
            // and playfield as they were then, not as they are at vblank.
            if (video_sink && line > 0 && line < vblank_line) video_sink->draw_through(*this, static_cast<int>(line) - 1);
            if (line == 0 && pending_scroll_y_ >= 0) {
                playfield_scroll_y_ = pending_scroll_y_;
                pending_scroll_y_ = -1;
            }
            if (line == vblank_line) {
                if (video_sink) video_sink->vblank(*this);
                video_int_ = (interrupt_enable_ & 8) != 0;
                ++frames_;
                if (log) log->push_back({'F', sound_ram_[0x02], t});   // a frame, with the sound program's status
                if (on_vblank) on_vblank(frames_);
            }
            next_scanline_event_ = line + 64 <= vblank_line ? t + 64 * cycles_per_scanline
                                                            : t - line * cycles_per_scanline + cycles_per_frame;
        } else if (t == next_sound_irq_) {
            if (!sound_reset_) sound_irq_ = true;   // MAME's periodic interrupt skips a CPU held in reset
            if (log && !sound_reset_) log->push_back({'Q', 0, t});
            next_sound_irq_ += sound_irq_period;
        } else {
            watchdog_expired_ = true;
            watchdog_deadline_ = t + watchdog_period;
        }
    }
}

bool Machine::take_watchdog_expiry() noexcept {
    const bool expired = watchdog_expired_;
    watchdog_expired_ = false;
    return expired;
}

} // namespace qilin::sys2
