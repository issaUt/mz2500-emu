#pragma once
#include <SDL.h>
#include <cstring>

enum class SlashDrive { Unknown, Host, Hos };

template<class Ram> SlashDrive slash_drive(const Ram& ram)
{
    constexpr unsigned fs = 6 * 8192;
    if (ram.size() < fs + 17) return SlashDrive::Unknown;
    // The standalone filesystem owns HOS even if a Japanese IME is installed.
    if (ram[0x3c8] == 6 && !std::memcmp(ram.data()+fs+3, "FS06", 4) &&
        !std::memcmp(ram.data()+fs+13, "HOS1", 4)) return SlashDrive::Hos;
    // Check the live RST 38h vector too: a signature may remain after exit.
    if (ram[0x38] == 0xc3 && ram[0x39] == 0x10 && ram[0x3a] == 0x18 &&
        !std::memcmp(ram.data()+0x1800, "sDMG", 4)) return SlashDrive::Host;
    return SlashDrive::Unknown;
}
#include <array>
#include <cstdint>
#include <deque>
#include <string>
#ifdef _WIN32
#include <SDL_syswm.h>
#include <imm.h>
#elif defined(__linux__) && !defined(__EMSCRIPTEN__)
#include <iconv.h>
#endif

// Host input for standalone slash. M25 owns Shift+Convert whenever KKAN or JISHO is installed.
struct SlashIme {
    static bool configured() {
        if(const auto* setting=SDL_getenv("MZ25_IME"))return std::string(setting)=="1";
#if defined(_WIN32) || defined(__EMSCRIPTEN__)
        return true;
#else
        return false;
#endif
    }
    bool enabled=configured();
    bool available=false, active=false, rejected=false;
    std::deque<unsigned char> bytes;
    Uint32 last=0;
    std::string composing;
    int caret=0;
    void clear_preview(){composing.clear();caret=0;}
    template<class Ram> static bool compatible(const Ram& r) {
        constexpr unsigned fs=6*8192+3;
        return r.size()>fs+4 && r[fs]=='F' && r[fs+1]=='S' && r[fs+2]=='0' && r[fs+3]=='6'
            && r[0x3c8]==6 && r[0x348]==0x3b && !r[0x349] && !r[0x34a]
            && r[0x34b]==0x3b && !r[0x34c] && !r[0x34d];
    }
    void stop(bool discard=false) {
        if(active) SDL_StopTextInput();
        active=false; rejected=false; pending=false; clear_preview();
        if(discard) bytes.clear();
    }
    void select(bool use) {
        available=enabled && use;
        if(!available) stop(true);
        if(!bytes.empty() && SDL_GetTicks()-last>5000) bytes.clear();
    }
    static std::string encode(const std::string& input) {
        if(input.empty() || input.size()>255) return {};
        char out[512];
#ifdef _WIN32
        wchar_t wide[256];
        const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input.data(),int(input.size()),wide,256);
        if(!n)return {};
        BOOL replaced=FALSE;
        const int count=WideCharToMultiByte(932,WC_NO_BEST_FIT_CHARS,wide,n,out,sizeof out,nullptr,&replaced);
        if(replaced || !count)return {};
#elif defined(__linux__) && !defined(__EMSCRIPTEN__)
        auto cd=iconv_open("CP932","UTF-8");
        if(cd==(iconv_t)-1)return {};
        auto in=const_cast<char*>(input.data());auto dst=out;
        size_t left=input.size(),room=sizeof out;
        const auto result=iconv(cd,&in,&left,&dst,&room);
        iconv_close(cd);
        if(result==size_t(-1) || left)return {};
        const auto count=dst-out;
#else
        const int count=0;
#endif
        for(int i=0;i<count;++i)if(static_cast<unsigned char>(out[i])<32 || out[i]==127)return {};
        return std::string(out,count);
    }
    bool pending=false;
    bool toggle(SDL_Window* window) {
        if(!available)return false;
        if(active){stop();return true;}
        active=true;
        SDL_StartTextInput();
#ifdef _WIN32
        SDL_SysWMinfo info{}; SDL_VERSION(&info.version);
        if(window && SDL_GetWindowWMInfo(window,&info)){
            const auto hwnd=info.info.win.window;
            if(auto context=ImmGetContext(hwnd)){
                ImmSetOpenStatus(context,TRUE);
                DWORD mode=0,sentence=0;
                if(ImmGetConversionStatus(context,&mode,&sentence))
                    ImmSetConversionStatus(context,(mode|IME_CMODE_NATIVE|IME_CMODE_FULLSHAPE)&~IME_CMODE_KATAKANA,sentence);
                ImmReleaseContext(hwnd,context);
            }
        }
#endif
        return true;
    }
    bool handle(SDL_Window* window,const SDL_Event& e) {
#ifdef __EMSCRIPTEN__
        // Browser composition is handled by the focused HTML input.
        return false;
#endif
        if(!available)return false;
        if(e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_FOCUS_LOST){stop(true);return false;}
        if(e.type==SDL_KEYDOWN && e.key.keysym.scancode==SDL_SCANCODE_INTERNATIONAL4
            && (e.key.keysym.mod & KMOD_SHIFT)){
            if(e.key.repeat)return true;
            pending=false;
            return toggle(window);
        }
        if(!active)return false;
#if SDL_VERSION_ATLEAST(2,0,22)
        if(e.type==SDL_TEXTEDITING_EXT){
            composing=e.editExt.text?e.editExt.text:"";
            caret=e.editExt.start;
            return true;
        }
#endif
        if(e.type==SDL_TEXTEDITING){
            composing=e.edit.text;
            caret=e.edit.start;
            return true;
        }
        // Preserve ordering with committed text. The host owns navigation during conversion.
        if(e.type==SDL_KEYDOWN){
            unsigned char code=0;
            switch(e.key.keysym.scancode){
            case SDL_SCANCODE_RETURN:
            case SDL_SCANCODE_KP_ENTER: code=0x0d; break;
            case SDL_SCANCODE_RIGHT: code=0x1c; break;
            case SDL_SCANCODE_LEFT: code=0x1d; break;
            case SDL_SCANCODE_UP: code=0x1e; break;
            case SDL_SCANCODE_DOWN: code=0x1f; break;
            case SDL_SCANCODE_BACKSPACE: code=0x08; break;
            default: return true;
            }
            if(composing.empty() && !(code==0x0d && e.key.repeat) &&
               !(e.key.keysym.mod & (KMOD_CTRL|KMOD_ALT|KMOD_GUI|KMOD_SHIFT))){
                rejected=bytes.size()>=1024;
                if(!rejected){bytes.push_back(code);last=SDL_GetTicks();}
            }
            return true;
        }
        if(e.type==SDL_TEXTINPUT){
            clear_preview();
            auto encoded=encode(e.text.text);
            rejected=encoded.empty() || bytes.size()+encoded.size()>1024;
            if(!rejected){bytes.insert(bytes.end(),encoded.begin(),encoded.end());last=SDL_GetTicks();}
            return true;
        }
        // Leave key-up visible to the matrix, including the initiating Shift.
        return e.type==SDL_KEYDOWN;
    }
    // Feed the standard IOCS key ring as well as nonblocking INKEY callers.
    // The console can already be inside ROM's blocking line editor when host
    // text arrives. Both ROMs use flags/code pairs in 08C0h..08FFh, with
    // producer/consumer offsets at 2452h/2453h in the system work RAM.
    // Producers and consumers mask IRQs: defer while IFF1 is clear so host
    // injection cannot interrupt a partially committed queue operation.
    template<class Ram> unsigned enqueue_keyboard(Ram& r, bool interrupts_enabled) {
        if (!available || !interrupts_enabled || !compatible(r)) return 0;
        unsigned written = 0;
        while (!bytes.empty()) {
            const unsigned write = r[0x2452], read = r[0x2453];
            if ((write & 0xc1) != 0xc0 || (read & 0xc1) != 0xc0) break;
            const unsigned next = ((write + 2) & 0xff) | 0xc0;
            if (next == read) break;
            r[0x800 + uint8_t(write + 1)] = 0; // Text, not a function-key token.
            r[0x800 + next] = bytes.front();
            r[0x2452] = next; // Publish only after flags and data are complete.
            bytes.pop_front();
            ++written;
        }
        if (written) last = SDL_GetTicks();
        return written;
    }
    // Supply one confirmed byte to the guest's nonblocking IOCS INKEY call.
    template<class CPU,class Ram,class Map>
    bool inkey(CPU& cpu,Ram& r,Map map) {
        if(bytes.empty() || !available || (cpu.af>>8)!=4 || !compatible(r))return false;
        const auto addr=[&](int v){return unsigned(map(uint16_t(v)));};
        const auto lo=addr(cpu.sp),hi=addr(cpu.sp+1);
        if(lo>=0x40000 || hi>=0x40000 || lo==hi)return false;
        const uint16_t ret=r[lo]+256*r[hi];
        const auto op=addr(ret-1),svc=addr(ret);
        if(op>=0x40000 || svc>=0x40000 || r[op]!=0xdf || r[svc]!=13)return false;
        r[lo]=uint8_t(ret+1);r[hi]=uint8_t((ret+1)>>8);
        cpu.bc=unsigned(bytes.front())<<8; bytes.pop_front(); last=SDL_GetTicks();
        cpu.af&=0xff00;
        return true;
    }
};
