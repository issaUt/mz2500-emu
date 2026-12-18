#pragma once

#include <SDL.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <array>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <functional>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "sdl/sdl_menu_font.h"
#include "sdl/sdl_terminal.h"
#include "debugger/debug_video_view.h"
#include "vendor/chips/z80.h"
#define CHIPS_UTIL_IMPL
#include "vendor/chips/z80dasm.h"
#undef CHIPS_UTIL_IMPL

class SdlDebugger {
public:
    struct Address {
        bool physical;
        unsigned value;
        unsigned limit() const { return physical ? 0x80000 : 0x10000; }
    };
    using Peek = std::function<int(Address)>;
    using Poke = std::function<bool(Address, int)>;
    using Mapping = std::function<int(unsigned)>;

    SdlDebugger(Peek read, Poke write, Mapping mapping)
        : peek(std::move(read)), poke(std::move(write)), mapped(std::move(mapping)) {}
    ~SdlDebugger() { close(); }

#ifdef __EMSCRIPTEN__
    bool has_breakpoints() const { return !breakpoints.empty() || !access_hit.empty(); }
    bool matches_breakpoint(unsigned pc) const
    {
        return !access_hit.empty() || matches_memory_breakpoint(Access::Execute, pc);
    }

    std::string run_web_command(std::string command, unsigned pc)
    {
        paused = true;
        displayed_pc = pc;
        input = std::move(command);
        execute(input == "\t");
        std::string report;
        for (const auto& row : output) report += row + "\n";
        return report;
    }
#endif

    bool open()
    {
        if (window) {
            SDL_RaiseWindow(window);
        } else {
            window = SDL_CreateWindow("MZ-2500 Debugger", SDL_WINDOWPOS_CENTERED,
                SDL_WINDOWPOS_CENTERED, debugger_width, debugger_height, SDL_WINDOW_RESIZABLE);
            if (!window) return false;
            renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
            if (!renderer || SDL_RenderSetLogicalSize(renderer, debugger_width, debugger_height) < 0) {
                close();
                return false;
            }
        }
        pause_requested = true;
        return true;
    }

    void observe_memory(bool writing, unsigned address)
    {
#ifndef __EMSCRIPTEN__
        if (!window) return;
#endif
        if (access_hit.empty() && matches_memory_breakpoint(writing ? Access::Write : Access::Read, address))
            access_hit = std::string(writing ? "write " : "read ") + hex(address, 4) + "h";
    }

    void observe_io(bool writing, unsigned address)
    {
#ifndef __EMSCRIPTEN__
        if (!window) return;
#endif
        if (!access_hit.empty()) return;
        for (const auto& bp : io_breakpoints) {
            if (bp.writing == writing && (address & (bp.full ? 0xffffu : 0xffu)) == bp.port) {
                access_hit = std::string(writing ? "OUT " : "IN ") + hex(address, 4) + "h";
                break;
            }
        }
    }

    std::string take_access_hit()
    {
        std::string result;
        result.swap(access_hit);
        return result;
    }

    bool boundary(unsigned pc, std::uint16_t sp)
    {
        if (!window) return false;
        track_calls(pc, sp);
        previous_pc[history_index] = pc;
        history_index = (history_index + 1) % previous_pc.size();
        history_size = std::min(history_size + 1, unsigned(previous_pc.size()));
        const auto io = take_access_hit();
        const bool returned = step_target && step_target->returned(pc, sp);
        paused = pause_requested || !io.empty() || returned || matches_memory_breakpoint(Access::Execute, pc);
        pause_requested = false;
        if (paused) {
            step_target.reset();
            displayed_pc = pc;
            status = "Paused at " + hex(pc, 4) + (io.empty() ? "" : " after " + io);
            if (!step_action.empty()) status = std::string(step_action) + " | " + status;
        }
        return paused;
    }

    bool handle(const SDL_Event& event)
    {
        if (pcg_view.handle(event, DebugVideoView::Kind::Pcg) || vram_view.handle(event, DebugVideoView::Kind::Graphics) ||
            text_view.handle(event, DebugVideoView::Kind::Text)) return true;
        if (!window) return false;
        const auto id = SDL_GetWindowID(window);
        if (event.type == SDL_WINDOWEVENT && event.window.windowID == id) {
            if (event.window.event == SDL_WINDOWEVENT_CLOSE) close();
            else if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) SDL_StartTextInput();
            else if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) SDL_StopTextInput();
            return true;
        }
        if (event.type == SDL_TEXTINPUT && event.text.windowID == id) {
            if (input.size() < 1024) input += event.text.text;
            return true;
        }
        if ((event.type == SDL_KEYUP || event.type == SDL_KEYDOWN) && event.key.windowID == id) {
            if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                switch (event.key.keysym.sym) {
                case SDLK_ESCAPE: close(); break;
                case SDLK_F1:
                    if (paused) resume();
                    else pause_requested = true;
                    break;
                case SDLK_F5: resume(); break;
                case SDLK_F6: pause_requested = true; break;
                case SDLK_F11: toggle_disassembly_pane(); break;
                case SDLK_F10: pcg_view.open("PCG"); break;
                case SDLK_F8: vram_view.open("GVRAM"); break;
                case SDLK_F9: text_view.open("TVRAM"); break;
                case SDLK_F2: step("Step In", {}); break;
                case SDLK_F3: step("Step Over", call_return(displayed_pc, last_sp)); break;
                case SDLK_F4:
                    if (!paused) break;
                    if (call_frames.empty()) status = "Step Out: no caller tracked.";
                    else step("Step Out", call_frames.back());
                    break;
                case SDLK_F7:
                    if (event.key.keysym.mod & KMOD_SHIFT)
                        step("Step Over", call_return(displayed_pc, last_sp));
                    else step("Step In", {});
                    break;
                case SDLK_BACKSPACE:
                    if (!input.empty()) input.pop_back();
                    break;
                case SDLK_RETURN: execute((event.key.keysym.mod & KMOD_SHIFT) != 0); break;
                default: break;
                }
            }
            return true;
        }
        return (event.type == SDL_MOUSEBUTTONUP || event.type == SDL_MOUSEBUTTONDOWN) && event.button.windowID == id;
    }

    bool stopped() const { return paused; }

    void reset_execution_tracking()
    {
        step_target.reset();
        call_frames.clear();
        step_action = {};
        history_size = history_index = 0;
    }
    std::function<std::vector<std::string>()> pico_status;

    void paint(const z80_t& cpu, unsigned pc, const std::array<unsigned, 8>& map,
        const RasterText& text, const GraphicsFrame& graphics, SdlTerminal& terminal)
    {
        const bool expanded = graphics.uses_expanded_palette(text.expanded_palette);
        const auto palette = expanded ? graphics.expanded_text_palette() : TextPalette{};
        pcg_view.paint_pcg(text.pcg, expanded ? &palette : nullptr);
        vram_view.paint_vram(graphics, expanded, terminal, text);
        text_view.paint_pages("TVRAM", SdlTerminal::debug_text_pages(text),
            [&](auto* pixels, unsigned page) { terminal.debug_render_text(pixels, text, graphics, page + 1); });
        if (!renderer) return;
        displayed_pc = pc;
        SDL_SetRenderDrawColor(renderer, 24, 32, 42, 255);
        SDL_RenderClear(renderer);
        line(8, "F1 Run/Pause F2 Step In F3 Step Over F4 Step Out F8 GVRAM F9 TVRAM F10 PCG F11 Disasm");
        line(22, status);
        const int mapped_pc = mapped(pc);
        const auto block_pc = mapped_pc < 0 ? "--:----" :
            hex(unsigned(mapped_pc) >> 13, 2) + ":" + hex(unsigned(mapped_pc) & 0x1fff, 4);
        const auto register_prefix = "PC " + hex(pc, 4) + "  " + block_pc +
            "  SP " + hex(cpu.sp, 4) + "  IX " + hex(cpu.ix, 4) + "  IY " + hex(cpu.iy, 4) + "  ";
        line(40, register_prefix + "AF  " + hex(cpu.af, 4) + "   BC  " + hex(cpu.bc, 4) +
            "   DE  " + hex(cpu.de, 4) + "   HL  " + hex(cpu.hl, 4));
        std::string flags = "SZ5H3PNC";
        std::string flag_bits;
        for (unsigned bit = 0; bit < flags.size(); ++bit) {
            const bool set = (cpu.f & (0x80 >> bit)) != 0;
            flag_bits += set ? '1' : '0';
            if (!set) flags[bit] = '-';
        }
        auto flag_prefix = "F  " + flag_bits + "   " + flags;
        flag_prefix.resize(register_prefix.size(), ' ');
        line(54, flag_prefix + "AF' " + hex(cpu.af2, 4) + "   BC' " + hex(cpu.bc2, 4) +
            "   DE' " + hex(cpu.de2, 4) + "   HL' " + hex(cpu.hl2, 4));
        line(68, "I " + hex(cpu.i, 2) + "   R " + hex(cpu.r, 2) + "   IM " + hex(cpu.im, 1) +
            "   IFF1 " + hex(cpu.iff1, 1) + "   IFF2 " + hex(cpu.iff2, 1));
        line(86, "Z80 WINDOW   BLOCK   PHYSICAL   TYPE");
        for (unsigned i = 0; i < map.size(); ++i) {
            const auto page = map[i];
            line(100 + 14 * i, hex(i * 8192, 4) + "-" + hex(i * 8192 + 8191, 4) + "    " +
                hex(page, 2) + "       " + hex(page * 8192, 5) + "      " + memory_type(page));
        }
        line(216, "Z80: 0x0010 / 0010h   512 KiB: @000010   Block: 01:0000");
        line(230, "dump ADDR   break ADDR   clear ADDR   list   help");
        std::vector<std::string> step_listing;
        if (paused && (split_disassembly || !step_action.empty())) {
            const bool inline_iocs = !terminal.uses_compatibility_tape_audio();
            Address before{false, pc};
            const auto preceding = preceding_instructions(before, 8, inline_iocs);
            for (auto row = preceding.rbegin(); row != preceding.rend(); ++row)
                step_listing.push_back("~ " + row->text);
            append_disassembly({false, pc}, step_listing, inline_iocs);
        }
        const auto& displayed = !split_disassembly && !step_listing.empty() ? step_listing
            : show_pico && pico_status ? pico_status() : output;
        constexpr int result_top = 250, line_pitch = 14, input_top = 614;
        constexpr unsigned result_lines = (input_top - result_top) / line_pitch;
        for (unsigned row = 0; row < displayed.size() && row < result_lines; ++row)
            line(result_top + line_pitch * row, displayed[row]);
        line(input_top, "> " + (input.size() > 83 ? input.substr(input.size() - 83) : input));
        if (split_disassembly) {
            constexpr int pane_left = debugger_width;
            SDL_SetRenderDrawColor(renderer, 18, 25, 34, 255);
            const SDL_Rect pane{pane_left, 0, disassembly_width, debugger_height};
            SDL_RenderFillRect(renderer, &pane);
            SDL_SetRenderDrawColor(renderer, 58, 76, 94, 255);
            SDL_RenderDrawLine(renderer, pane_left, 0, pane_left, debugger_height - 1);
            const int pane_right = pane_left + disassembly_width - 16;
            line(8, paused ? "Disassembly  PC " + hex(pc, 4) : "Disassembly  Running", pane_left, pane_right);
            for (unsigned row = 0; row < step_listing.size(); ++row) {
                const int y = 38 + line_pitch * int(row);
                if (step_listing[row].front() == '>') {
                    SDL_SetRenderDrawColor(renderer, 42, 66, 91, 255);
                    const SDL_Rect current{pane_left + 1, y, disassembly_width - 1, line_pitch};
                    SDL_RenderFillRect(renderer, &current);
                }
                line(y, step_listing[row], pane_left, pane_right);
            }
        }
        SDL_RenderPresent(renderer);
    }

private:
    static std::string hex(unsigned value, unsigned digits)
    {
        char buffer[12];
        std::snprintf(buffer, sizeof(buffer), "%0*X", int(digits), value);
        return buffer;
    }

    static std::string address_text(int value, unsigned digits)
    {
        return value < 0 ? std::string(digits, '-') : hex(unsigned(value), digits);
    }

    static std::string memory_type(unsigned block)
    {
        if (block < 0x20) return "RAM";
        if (block < 0x30) return "GVRAM";
        if (block < 0x34) return "GVRAM ALU";
        if (block < 0x38) return "IPL ROM";
        if (block == 0x38) return "TEXT VRAM";
        if (block == 0x39) return "PCG/KANJI";
        if (block == 0x3a) return "DICT ROM";
        return "UNMAPPED";
    }

    static std::optional<unsigned> number(std::string_view word, unsigned max)
    {
        if (word.empty()) return {};
        if (word.size() >= 2 && word[0] == '0' && (word[1] == 'x' || word[1] == 'X'))
            word.remove_prefix(2);
        else if (word.back() == 'h' || word.back() == 'H')
            word.remove_suffix(1);
        if (word.empty()) return {};
        unsigned value = 0;
        const auto result = std::from_chars(word.data(), word.data() + word.size(), value, 16);
        if (result.ec != std::errc{} || result.ptr != word.data() + word.size() || value > max) return {};
        return value;
    }

    static std::optional<Address> address(std::string_view word)
    {
        if (word.empty()) return {};
        if (word.front() == '@') {
            if (const auto value = number(word.substr(1), 0x7ffff)) return Address{true, *value};
        } else if (const auto split = word.find(':'); split != std::string_view::npos) {
            const auto block = number(word.substr(0, split), 0x3f);
            const auto offset = number(word.substr(split + 1), 0x1fff);
            if (block && offset) return Address{true, *block * 8192 + *offset};
        } else if (const auto value = number(word, 0xffff)) return Address{false, *value};
        return {};
    }

    std::string location(Address addr) const { return (addr.physical ? "@" : "") + hex(addr.value, addr.physical ? 6 : 4); }

    struct Instruction {
        Address next;
        std::string text;
    };

    Instruction disassemble(Address start) const
    {
        struct Context {
            const SdlDebugger& debugger;
            Address addr;
            std::string bytes, mnemonic;
            bool missing = false;
        } ctx{*this, start, {}, {}};
        const auto in = [](void* opaque) -> std::uint8_t {
            auto& c = *static_cast<Context*>(opaque);
            const int value = c.addr.value < c.addr.limit() ? c.debugger.peek(c.addr) : -1;
            c.missing |= value < 0;
            c.bytes += address_text(value, 2) + " ";
            ++c.addr.value;
            return value < 0 ? 0 : static_cast<std::uint8_t>(value);
        };
        const auto out = [](char ch, void* opaque) { static_cast<Context*>(opaque)->mnemonic += ch; };
        z80dasm_op(static_cast<std::uint16_t>(start.value), in, out, &ctx);
        if (ctx.bytes.size() < 15) ctx.bytes.append(15 - ctx.bytes.size(), ' ');
        return {ctx.addr, location(start) + "  " + ctx.bytes + (ctx.missing ? "Unavailable" : ctx.mnemonic)};
    }

    Address append_disassembly(Address start, std::vector<std::string>& rows, bool inline_iocs = false) const
    {
        auto at = start;
        while (at.value < at.limit() && rows.size() < disassembly_rows) {
            const auto instruction = disassemble(at);
            rows.push_back((at.value == start.value ? "> " : "  ") + instruction.text);
            const bool iocs = inline_iocs && peek(at) == 0xdf;
            at = instruction.next;
            if (iocs && at.value < at.limit() && rows.size() < disassembly_rows) {
                const auto service = peek(at);
                if (service >= 0) {
                    rows.push_back("  " + location(at) + "  " + hex(service, 2) + "             DB " +
                        hex(service, 2) + "h  ; IOCS service");
                    ++at.value;
                }
            }
        }
        return at;
    }

    void execute(bool backwards = false);

    static constexpr int debugger_width = 720;
    static constexpr int debugger_height = 632;
    static constexpr int disassembly_width = 448;

    void toggle_disassembly_pane()
    {
        const bool enable = !split_disassembly;
        const int width = debugger_width + (enable ? disassembly_width : 0);
        if (SDL_RenderSetLogicalSize(renderer, width, debugger_height) < 0) {
            status = "Cannot resize the disassembly pane.";
            return;
        }
        split_disassembly = enable;
        const int display = SDL_GetWindowDisplayIndex(window);
        SDL_Rect usable{};
        int actual_width = width, actual_height = debugger_height;
        if (display >= 0 && SDL_GetDisplayUsableBounds(display, &usable) == 0 && usable.w < width) {
            actual_width = usable.w;
            actual_height = debugger_height * actual_width / width;
        }
        SDL_SetWindowSize(window, actual_width, actual_height);
        if (display >= 0 && usable.w > 0) {
            int x, y;
            SDL_GetWindowPosition(window, &x, &y);
            const auto fit_x = std::clamp(x, usable.x, std::max(usable.x, usable.x + usable.w - actual_width));
            if (x != fit_x) SDL_SetWindowPosition(window, fit_x, y);
        }
    }

    void line(int y, std::string_view text, int left = 0, int right = debugger_width - 16)
    {
        SDL_SetRenderDrawColor(renderer, 230, 240, 248, 255);
        points.clear();
        int x = left + 12;
        for (unsigned char code : text) {
            if (x >= right) break;
            const auto* end = std::end(menu_glyphs);
            const auto* glyph = std::find_if(std::begin(menu_glyphs), end,
                [code](const MenuGlyph& g) { return g.code == code; });
            if (glyph == end) { x += 8; continue; }
            for (unsigned row = 0; row < 16; ++row)
                for (unsigned col = 0; col < glyph->width; ++col)
                    if (glyph->rows[row] & (1u << col)) points.push_back({x + int(col), y + int(row)});
            x += glyph->width;
        }
        if (!points.empty()) SDL_RenderDrawPoints(renderer, points.data(), int(points.size()));
    }

    void close()
    {
        if (window) SDL_StopTextInput();
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        renderer = nullptr;
        window = nullptr;
        paused = pause_requested = false;
        split_disassembly = false;
        reset_execution_tracking();
        access_hit.clear();
    }

    DebugVideoView pcg_view, vram_view, text_view;
    Peek peek;
    Poke poke;
    Mapping mapped;
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    struct ReturnTarget {
        std::uint16_t next;
        std::uint16_t sp;
        bool io_service;

        bool returned(unsigned pc, std::uint16_t current_sp) const
        {
            return current_sp == sp &&
                (pc == next || (io_service && pc == std::uint16_t(next + 1)));
        }
    };

    std::optional<ReturnTarget> call_return(unsigned pc, std::uint16_t sp) const
    {
        auto address = std::uint16_t(pc);
        int opcode = peek({false, address});
        // DD/FD prefixes are ignored by CALL and RST.
        while (opcode == 0xdd || opcode == 0xfd) {
            if (++address == std::uint16_t(pc)) return {};
            opcode = peek({false, address});
        }
        if (opcode < 0) return {};
        if (opcode == 0xcd || (opcode & 0xc7) == 0xc4)
            return ReturnTarget{std::uint16_t(address + 3), sp, false};
        if ((opcode & 0xc7) == 0xc7)
            // IOCS RST 18h consumes an inline service byte before returning.
            return ReturnTarget{std::uint16_t(address + 1), sp, opcode == 0xdf};
        return {};
    }

    void track_calls(unsigned pc, std::uint16_t sp)
    {
        const auto returned = std::find_if(call_frames.rbegin(), call_frames.rend(),
            [=](const ReturnTarget& frame) { return frame.returned(pc, sp); });
        if (returned != call_frames.rend()) call_frames.erase(std::prev(returned.base()), call_frames.end());
        if (history_size && sp == std::uint16_t(last_sp - 2)) {
            const auto last = previous_pc[(history_index + previous_pc.size() - 1) % previous_pc.size()];
            const auto caller = call_return(last, last_sp);
            if (caller) {
                const auto lo = peek({false, sp});
                const auto hi = peek({false, std::uint16_t(sp + 1)});
                if (lo >= 0 && hi >= 0 && unsigned(lo | (hi << 8)) == caller->next) {
                    if (call_frames.size() == 256) call_frames.erase(call_frames.begin());
                    call_frames.push_back(*caller);
                }
            }
        }
        last_sp = sp;
    }

    void resume()
    {
        step_target.reset();
        step_action = {};
        paused = pause_requested = false;
        status = "Running";
    }

    void step(std::string_view action, std::optional<ReturnTarget> target)
    {
        if (!paused) return;
        step_action = action;
        step_target = target;
        paused = false;
        pause_requested = !target;
        status = std::string(action) + " from " + hex(displayed_pc, 4);
    }

    std::optional<ReturnTarget> step_target;
    std::vector<ReturnTarget> call_frames;
    std::string_view step_action;
    std::uint16_t last_sp = 0;
    bool paused = false;
    bool pause_requested = false;
    bool show_pico = false;
    bool split_disassembly = false;
    enum class Access { Execute, Read, Write };
    struct MemoryBreakpoint {
        Access access;
        Address address;
        std::optional<unsigned> block;
    };
    std::vector<MemoryBreakpoint> breakpoints;
    bool matches_memory_breakpoint(Access access, unsigned address) const
    {
        for (const auto& bp : breakpoints) {
            if (bp.access != access) continue;
            if (bp.address.physical) {
                if (int(bp.address.value) == mapped(address)) return true;
            } else if (bp.address.value == address &&
                (!bp.block || (mapped(address) >= 0 && unsigned(mapped(address)) / 8192 == *bp.block))) return true;
        }
        return false;
    }
    std::string breakpoint_address(const MemoryBreakpoint& bp) const
    {
        return location(bp.address) + (bp.block ? ":" + hex(*bp.block, 2) + "h" : "");
    }

    std::string breakpoint_location(const MemoryBreakpoint& bp) const
    {
        const std::string prefix = bp.access == Access::Read ? "read " : bp.access == Access::Write ? "write " : "";
        return prefix + breakpoint_address(bp);
    }
    static std::size_t hex_digits(std::string_view text)
    {
        if (text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) text.remove_prefix(2);
        else if (!text.empty() && (text.back() == 'h' || text.back() == 'H')) text.remove_suffix(1);
        return text.size();
    }
    struct IoBreakpoint { bool writing; bool full; unsigned port; };
    std::vector<IoBreakpoint> io_breakpoints;
    std::string access_hit;
    static std::string io_port(const IoBreakpoint& bp)
    {
        return (bp.full ? "@" : "") + hex(bp.port, bp.full ? 4 : 2) + "h";
    }

    static std::string io_location(const IoBreakpoint& bp)
    {
        return std::string(bp.writing ? "OUT " : "IN ") + io_port(bp);
    }
    std::array<unsigned, 5> previous_pc{};
    unsigned history_index = 0, history_size = 0, displayed_pc = 0;
    std::vector<SDL_Point> points;
    std::vector<std::string> output;
    enum class DumpFormat { Linear, Block, Both };
    struct Continuation { Address next; unsigned dump_size; DumpFormat format = DumpFormat::Linear; };
    struct MemoryPage { Address start; Continuation continuation; std::vector<std::string> lines; };
    std::optional<Continuation> continuation;
    std::vector<MemoryPage> memory_pages;
    void remember_memory_page(Address start, bool continuing)
    {
        if (!continuing) memory_pages.clear();
        if (memory_pages.size() == 64) memory_pages.erase(memory_pages.begin());
        memory_pages.push_back({start, *continuation, output});
    }
    static constexpr unsigned disassembly_rows = 24;
    static constexpr unsigned dump_bytes = 0x180;

    std::vector<Instruction> preceding_instructions(Address& end, unsigned count, bool inline_iocs = false) const
    {
        std::vector<Instruction> rows;
        while (end.value && rows.size() < count) {
            if (inline_iocs && end.value >= 2) {
                const Address rst{end.physical, end.value - 2};
                const int service = peek({end.physical, end.value - 1});
                if (peek(rst) == 0xdf && service >= 0) {
                    auto decoded = disassemble(rst);
                    decoded.text += " ; IOCS service " + hex(service, 2) + "h";
                    decoded.next = end;
                    rows.push_back(std::move(decoded));
                    end = rst;
                    continue;
                }
            }
            auto begin = end;
            bool found = false;
            for (unsigned size = std::min(4u, end.value); size; --size) {
                begin.value = end.value - size;
                auto decoded = disassemble(begin);
                if (decoded.next.value != end.value) continue;
                rows.push_back(std::move(decoded));
                found = true;
                break;
            }
            if (!found) {
                begin.value = end.value - 1;
                const auto byte = address_text(peek(begin), 2);
                rows.push_back({end, location(begin) + "  " + byte + "             DB " + byte});
            }
            end = begin;
        }
        return rows;
    }
    std::string input, status;
};

inline void SdlDebugger::execute(bool backwards)
{
    step_action = {};
    std::istringstream command(input);
    input.clear();
    std::string verb, word, length, filename;
    command >> verb >> word;
    const bool continuing = verb.empty();
    if (continuing && backwards) {
        if (!paused) output = {"Pause the machine before accessing memory."};
        else if (!memory_pages.empty()) {
            if (memory_pages.size() > 1) memory_pages.pop_back();
            else if (!continuation->dump_size && memory_pages.back().start.value) {
                const auto end = memory_pages.back().start;
                auto start = end;
                const auto rows = preceding_instructions(start, disassembly_rows);
                output.clear();
                for (auto row = rows.rbegin(); row != rows.rend(); ++row)
                    output.push_back("~ " + row->text);
                continuation = Continuation{end, 0};
                remember_memory_page(start, false);
                return;
            }
            continuation = memory_pages.back().continuation;
            output = memory_pages.back().lines;
        }
        return;
    }
    if (continuing && !continuation) return;
    if (continuing) {
        if (continuation->next.value >= continuation->next.limit()) {
            output = {"End of address space."};
            return;
        }
        verb = continuation->dump_size ? "dump" : "dis";
    }
    auto target = continuing ? std::optional<Address>{continuation->next} :
        verb == "dis" && word.empty() ? std::optional<Address>(Address{false, displayed_pc}) : address(word);
    auto dump_format = continuing ? continuation->format : DumpFormat::Linear;
    if (!continuing && (verb == "dump" || verb == "peek" || verb == "poke")) {
        const std::string_view argument = word;
        if (const auto split = argument.find(':'); split != std::string_view::npos) {
            const auto left = argument.substr(0, split);
            const auto right = argument.substr(split + 1);
            dump_format = DumpFormat::Block;
            if (hex_digits(left) == 4 && hex_digits(right) == 2) {
                const auto cpu_address = number(left, 0xffff);
                const auto block = number(right, 0x3f);
                target = cpu_address && block ? std::optional<Address>{{true, *block * 8192 + (*cpu_address & 0x1fff)}} : std::nullopt;
                dump_format = DumpFormat::Both;
            }
        }
    }
    const auto read_path = [&] {
        std::getline(command >> std::ws, filename);
        if (filename.size() >= 2 && filename.front() == '"' && filename.back() == '"')
            filename = filename.substr(1, filename.size() - 2);
        return !filename.empty();
    };
    output.clear();
    if (verb == "help") {
        show_pico = false;
        output = {"",
            "Breakpoints",
            "  break 600Eh                 Stop before executing an instruction",
            "  break read|write E000h      Stop after a memory read or write",
            "  break in|out B5h            Stop after I/O (B5h: low 8 bits, @12F5h: all 16)",
            "  list                        Show all breakpoints",
            "  clear ...                   Same arguments as break",
            "  Addresses: 600Eh (Z80), @01C00E (physical), 0E:000Eh (block offset)",
            "             600E:0Eh (Z80 + block), 0x600E (another hex spelling)",
            "",
            "Memory and disassembly",
            "  dump ADDR [SIZE]            Show bytes and ASCII",
            "  dis [ADDR]                  Disassemble around PC or from ADDR",
            "  blocks                      List physical blocks and memory types",
            "  peek ADDR                   Read one byte",
            "  poke ADDR BYTE              Write one byte",
#ifndef __EMSCRIPTEN__
            "  save ADDR SIZE PATH         Save raw bytes",
            "  load ADDR PATH              Load raw bytes",
            "  hexsave ADDR SIZE PATH      Save Intel HEX",
            "  hexload z80|physical PATH   Load Intel HEX",
            "  pico                        Show PICO bridge status",
#endif
            "",
            "Empty Enter: next page. Shift+Enter: previous page."};
        return;
    }
#ifdef __EMSCRIPTEN__
    if (verb != "dump" && verb != "dis" && verb != "blocks" &&
        verb != "break" && verb != "clear" && verb != "list" && verb != "peek" && verb != "poke") {
        output = {"Unknown command. Type help."};
        return;
    }
#endif
    show_pico = verb == "pico" && bool(pico_status);
    if (verb == "pico") {
        if (!show_pico) output = {"PICO support is unavailable in this build."};
        return;
    }
    if (verb == "blocks") {
        output = {"* mapped to Z80   ! unavailable in current configuration"};
        for (unsigned start = 0; start < 64; start += 6) {
            std::string row;
            for (unsigned block = start; block < std::min(64u, start + 6); ++block) {
                bool visible = false;
                for (unsigned window = 0; window < 8; ++window)
                    visible |= (mapped(window * 8192) >> 13) == int(block);
                const bool unavailable = peek({true, block * 8192}) < 0;
                const auto type = memory_type(block);
                row += hex(block, 2) + (visible ? '*' : ' ') +
                    (unavailable && type != "UNMAPPED" ? '!' : ' ') + type;
                row.append(10 - type.size(), ' ');
            }
            output.push_back(row);
        }
        return;
    }
    if (verb == "list") {
        output.emplace_back();
        if (breakpoints.empty() && io_breakpoints.empty()) {
            output.emplace_back("No breakpoints.");
            return;
        }
        const auto append_rule = [&](std::string kind, std::string target, std::string_view match) {
            kind.resize(12, ' ');
            target.resize(15, ' ');
            output.push_back(kind + target + std::string(match));
        };
        append_rule("Type", "Address/Port", "Match");
        for (const auto& bp : breakpoints) {
            const auto kind = bp.access == Access::Read ? "MEM READ" :
                bp.access == Access::Write ? "MEM WRITE" : "EXEC";
            const auto match = bp.address.physical ? "Physical" : bp.block ? "Z80 + block" : "Z80";
            append_rule(kind, breakpoint_address(bp), match);
        }
        for (const auto& bp : io_breakpoints)
            append_rule(bp.writing ? "I/O OUT" : "I/O IN", io_port(bp), bp.full ? "16 bits" : "Low 8 bits");
        return;
    }
    if ((verb == "break" || verb == "clear") &&
        (word == "in" || word == "out" || word == "IN" || word == "OUT")) {
        std::string port_text;
        command >> port_text;
        const bool full = !port_text.empty() && port_text.front() == '@';
        const auto port = number(std::string_view(port_text).substr(full ? 1 : 0), full ? 0xffff : 0xff);
        if (!port) {
            output = {"Use break or clear in|out PORT (00-FF or @0000-@FFFF)."};
            return;
        }
        const IoBreakpoint bp{word == "out" || word == "OUT", full, *port};
        const auto existing = std::find_if(io_breakpoints.begin(), io_breakpoints.end(), [&](const IoBreakpoint& rule) {
            return rule.writing == bp.writing && rule.full == bp.full && rule.port == bp.port;
        });
        if (verb == "clear") {
            if (existing != io_breakpoints.end()) io_breakpoints.erase(existing);
            output = {"Breakpoint cleared: " + io_location(bp)};
        } else if (existing == io_breakpoints.end() && io_breakpoints.size() + breakpoints.size() >= 12) {
            output = {"Breakpoint list is full."};
        } else {
            if (existing == io_breakpoints.end()) io_breakpoints.push_back(bp);
            output = {"Breakpoint set: " + io_location(bp)};
        }
        return;
    }
    if (verb == "hexload") {
        if (word != "z80" && word != "physical") {
            output = {"Specify z80 or physical."};
            return;
        }
    }
    if (verb == "break" || verb == "clear") {
        auto access = Access::Execute;
        if (word == "read" || word == "write") {
            access = word == "read" ? Access::Read : Access::Write;
            command >> word;
            if (!command) word.clear();
        }
        std::optional<unsigned> block;
        auto where = address(word);
        const auto split = word.find(':');
        if (split != std::string::npos && hex_digits(std::string_view(word).substr(0, split)) == 4 &&
            hex_digits(std::string_view(word).substr(split + 1)) == 2) {
            const auto cpu_address = number(std::string_view(word).substr(0, split), 0xffff);
            block = number(std::string_view(word).substr(split + 1), 0x3f);
            where = cpu_address && block ? std::optional<Address>{{false, *cpu_address}} : std::nullopt;
        }
        if (!where) {
            output = {"Invalid breakpoint address. Type help for commands."};
            return;
        }
        const MemoryBreakpoint rule{access, *where, block};
        const auto existing = std::find_if(breakpoints.begin(), breakpoints.end(), [&](const MemoryBreakpoint& bp) {
            return bp.access == rule.access && bp.block == rule.block &&
                bp.address.value == rule.address.value && bp.address.physical == rule.address.physical;
        });
        if (verb == "clear") {
            if (existing != breakpoints.end()) breakpoints.erase(existing);
            output = {"Breakpoint cleared: " + breakpoint_location(rule)};
        } else if (breakpoints.size() + io_breakpoints.size() >= 12 && existing == breakpoints.end()) {
            output = {"Breakpoint list is full."};
        } else {
            if (existing == breakpoints.end()) breakpoints.push_back(rule);
            output = {"Breakpoint set: " + breakpoint_location(rule)};
        }
        return;
    }
    if (verb != "hexload" && !target) {
        output = {"Invalid address. Type help for commands."};
        return;
    }
    if (!paused) {
        output = {"Pause the machine before accessing memory."};
        return;
    }
    const auto memory_label = [&](Address addr) {
        auto label = dump_format == DumpFormat::Block ? std::string{} : location(addr);
        if (dump_format != DumpFormat::Linear) {
            if (dump_format == DumpFormat::Both) label += ' ';
            label += hex(addr.value / 8192, 2) + ":" + hex(addr.value % 8192, 4);
        }
        return label;
    };
    if (verb == "peek" || verb == "poke") {
        const bool writing = verb == "poke";
        std::optional<unsigned> byte;
        if (writing) {
            command >> length;
            byte = number(length, 0xff);
        }
        if ((writing && !byte) || command >> filename) {
            output = {writing ? "Usage: poke ADDR BYTE (00h-FFh)." : "Usage: peek ADDR."};
            return;
        }
        if (writing && !poke(*target, *byte)) {
            output = {"Address is read-only or unavailable."};
            return;
        }
        const int value = writing ? int(*byte) : peek(*target);
        if (value < 0) {
            output = {"Address is unavailable."};
            return;
        }
        std::string result = memory_label(*target) + (writing ? " <- " : " = ") + hex(unsigned(value), 2) + "h";
        if (value >= 0x20 && value <= 0x7e) result += "  |" + std::string(1, char(value)) + "|";
        output = {std::move(result)};
        return;
    }
    if (verb == "dis") {
        const bool current = !continuing && !target->physical && target->value == displayed_pc;
        if (current && history_size > 1) {
            const auto count = history_size - 1;
            for (unsigned i = count; i > 0; --i) {
                const auto index = (history_index + previous_pc.size() - 1 - i) % previous_pc.size();
                output.push_back("  " + disassemble({false, previous_pc[index]}).text);
            }
        } else if (!continuing && target->value) {
            auto before = *target;
            const auto rows = preceding_instructions(before, 8);
            for (auto row = rows.rbegin(); row != rows.rend(); ++row)
                output.push_back("~ " + row->text);
        }
        continuation = Continuation{append_disassembly(*target, output), 0};
        remember_memory_page(*target, continuing);
        return;
    }
    if (verb == "dump" || verb == "save" || verb == "hexsave") {
        command >> length;
        const auto count = continuing
            ? std::optional<unsigned>{std::min(continuation->dump_size, target->limit() - target->value)}
            : length.empty() && verb == "dump" ? std::optional<unsigned>(std::min(dump_bytes, target->limit() - target->value)) : number(length, target->limit());
        if (!count || !*count || *count > target->limit() - target->value || (verb == "dump" && *count > dump_bytes)) {
            output = {"Size is outside the address space or dump limit (180h)."};
            return;
        }
        std::vector<std::uint8_t> data;
        data.reserve(*count);
        for (unsigned offset = 0; offset < *count; offset += 16) {
            Address addr{target->physical, target->value + offset};
            std::string row = memory_label(addr) + "  ";
            std::string ascii;
            for (unsigned i = 0; i < 16 && offset + i < *count; ++i, ++addr.value) {
                const int byte = peek(addr);
                if (byte < 0 && verb != "dump") { output = {"Range includes unavailable memory."}; return; }
                data.push_back(static_cast<std::uint8_t>(byte));
                if (verb == "dump") {
                    row += address_text(byte, 2) + " ";
                    ascii += byte >= 0x20 && byte <= 0x7e ? char(byte) : '.';
                }
            }
            if (verb == "dump") {
                row.append((16 - ascii.size()) * 3, ' ');
                output.push_back(row + " |" + ascii + "|");
            }
        }
        if (verb == "dump") {
            continuation = Continuation{{target->physical, target->value + *count},
                continuing ? continuation->dump_size : *count, dump_format};
            remember_memory_page(*target, continuing);
            return;
        }
        if (!read_path()) { output = {"Specify a file path."}; return; }
        std::ofstream file(std::filesystem::u8path(filename), std::ios::binary);
        if (verb == "save") {
            file.write(reinterpret_cast<const char*>(data.data()), data.size());
        } else {
            const auto record = [&](unsigned low, unsigned kind, const std::uint8_t* bytes, unsigned size) {
                unsigned sum = size + (low >> 8) + (low & 255) + kind;
                file << ':' << hex(size, 2) << hex(low, 4) << hex(kind, 2);
                for (unsigned i = 0; i < size; ++i) { sum += bytes[i]; file << hex(bytes[i], 2); }
                file << hex((-sum) & 255, 2) << '\n';
            };
            unsigned bank = 0;
            for (unsigned offset = 0; offset < data.size();) {
                const unsigned absolute = target->value + offset;
                const unsigned low = absolute & 0xffff;
                if (bank != absolute >> 16) {
                    bank = absolute >> 16;
                    const std::uint8_t high[]{0, static_cast<std::uint8_t>(bank)};
                    record(0, 4, high, 2);
                }
                const unsigned size = std::min({16u, 0x10000u - low, unsigned(data.size()) - offset});
                record(low, 0, data.data() + offset, size);
                offset += size;
            }
            record(0, 1, nullptr, 0);
        }
        file.close();
        output = {file ? "Saved " + std::to_string(*count) + " bytes." : "File write failed."};
        return;
    }
    if (verb != "load" && verb != "hexload") { output = {"Unknown command. Type help."}; return; }
    if (!read_path()) { output = {"Specify a file path."}; return; }
    std::ifstream file(std::filesystem::u8path(filename), std::ios::binary);
    if (!file) { output = {"Cannot open file."}; return; }
    const bool physical = target ? target->physical : word == "physical";
    const unsigned limit = Address{physical, 0}.limit();
    std::vector<std::pair<unsigned, std::uint8_t>> writes;
    if (verb == "load") {
        unsigned offset = target->value;
        for (int byte; (byte = file.get()) != EOF;) {
            if (offset == limit) { output = {"File exceeds address space."}; return; }
            writes.emplace_back(offset++, byte);
        }
        if (file.bad()) { output = {"File read failed."}; return; }
    } else {
        bool ended = false;
        unsigned base = 0;
        output = {"Invalid or unsupported Intel HEX record."};
        for (std::string row; std::getline(file, row);) {
            if (!row.empty() && row.back() == '\r') row.pop_back();
            if (row.empty()) continue;
            if (ended || row.front() != ':' || row.size() < 11 || row.size() > 521 || row.size() % 2 != 1) return;
            std::vector<unsigned> bytes;
            unsigned sum = 0;
            for (unsigned i = 1; i < row.size(); i += 2) {
                const auto value = number(std::string_view(row).substr(i, 2), 255);
                if (!value) return;
                bytes.push_back(*value);
                sum += *value;
            }
            const unsigned count = bytes[0], offset = bytes[1] * 256 + bytes[2], type = bytes[3];
            if (bytes.size() != count + 5 || sum % 256) return;
            if (type == 0) {
                if (std::uint64_t(base) + offset + count > limit || count > 0x10000 - offset ||
                    writes.size() + count > limit) return;
                for (unsigned i = 0; i < count; ++i) writes.emplace_back(base + offset + i, bytes[4 + i]);
            } else if (type == 1 && count == 0 && offset == 0) ended = true;
            else if ((type == 2 || type == 4) && count == 2 && offset == 0)
                base = (bytes[4] * 256 + bytes[5]) << (type == 2 ? 4 : 16);
            else if ((type != 3 && type != 5) || count != 4 || offset != 0) return;
        }
        if (!ended || file.bad()) return;
    }
    for (const auto& item : writes) {
        if (!poke({physical, item.first}, -1)) { output = {"Range includes ROM or unavailable memory."}; return; }
    }
    for (const auto& item : writes) poke({physical, item.first}, item.second);
    output = {"Loaded " + std::to_string(writes.size()) + " bytes."};
}
