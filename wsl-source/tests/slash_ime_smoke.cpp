#define SDL_MAIN_HANDLED
#include "sdl/slash_ime.h"
#include <stdexcept>
#include <iostream>
static void check(bool ok){if(!ok)throw std::runtime_error("slash IME mismatch");}
int main(){
    SDL_SetMainReady();
    SlashIme ime;
#ifdef _WIN32
    if(!SDL_getenv("MZ25_IME"))check(ime.enabled);
#endif
    ime.enabled=true;
    static std::array<unsigned char,0x40000> ram{};
    SDL_Event key{};
    key.type=SDL_KEYDOWN;key.key.keysym.scancode=SDL_SCANCODE_INTERNATIONAL4;
    key.key.keysym.mod=KMOD_SHIFT;
    const auto select=[&]{ime.select(SlashIme::compatible(ram));};
    select();check(!ime.handle(nullptr,key));
    check(slash_drive(ram)==SlashDrive::Unknown);
    SDL_memcpy(ram.data()+0x1800,"sDMG",4);
    check(slash_drive(ram)==SlashDrive::Unknown);
    ram[0x38]=0xc3;ram[0x39]=0x10;ram[0x3a]=0x18;
    check(slash_drive(ram)==SlashDrive::Host);
    SDL_memcpy(ram.data()+6*8192+3,"FS06",4);
    SDL_memcpy(ram.data()+6*8192+13,"HOS1",4);
    ram[0x3c8]=6;
    check(slash_drive(ram)==SlashDrive::Hos);
    ram[0x3c8]=6;ram[0x348]=ram[0x34b]=0x3b;
    select();
    auto plain=key;plain.key.keysym.mod=0;check(!ime.handle(nullptr,plain));
    plain.key.keysym.scancode=SDL_SCANCODE_F8;check(!ime.handle(nullptr,plain));
    ime.pending=true;
    check(ime.handle(nullptr,key)&&ime.active&&!ime.pending);
    check(ime.toggle(nullptr)&&!ime.active);
    check(ime.toggle(nullptr)&&ime.active);
    SDL_Event pre{};pre.type=SDL_TEXTEDITING;
    SDL_strlcpy(pre.edit.text,u8"にほんご",sizeof(pre.edit.text));pre.edit.start=4;
    check(ime.handle(nullptr,pre)&&ime.composing==u8"にほんご"&&ime.bytes.empty()&&ime.caret==4);
    SDL_strlcpy(pre.edit.text,u8"日本語",sizeof(pre.edit.text));
    check(ime.handle(nullptr,pre)&&ime.composing==u8"日本語"&&ime.bytes.empty());
    pre.edit.text[0]=0;
    check(ime.handle(nullptr,pre)&&ime.composing.empty()&&ime.bytes.empty());
    SDL_strlcpy(pre.edit.text,u8"日本語",sizeof(pre.edit.text));
    check(ime.handle(nullptr,pre));
#if SDL_VERSION_ATLEAST(2,0,22)
    SDL_Event ext{};ext.type=SDL_TEXTEDITING_EXT;
    char phrase[]=u8"にほんごをにゅうりょく";
    ext.editExt.text=phrase;ext.editExt.start=11;
    check(ime.handle(nullptr,ext)&&ime.composing==phrase&&ime.bytes.empty());
#endif
    SDL_Event enter{};enter.type=SDL_KEYDOWN;
    enter.key.keysym.scancode=SDL_SCANCODE_RETURN;
    check(ime.handle(nullptr,enter)&&ime.bytes.empty());
    const SDL_Scancode navigation[]={SDL_SCANCODE_RIGHT,SDL_SCANCODE_LEFT,
        SDL_SCANCODE_UP,SDL_SCANCODE_DOWN,SDL_SCANCODE_BACKSPACE};
    for(auto scan:navigation){
        auto nav=enter;nav.key.keysym.scancode=scan;
        check(ime.handle(nullptr,nav)&&ime.bytes.empty());
    }
    SDL_Event commit{};commit.type=SDL_TEXTINPUT;
    SDL_strlcpy(commit.text.text,u8"日本語",sizeof(commit.text.text));
    check(ime.handle(nullptr,commit)&&ime.bytes.size()==6&&ime.composing.empty());
    enter.key.repeat=1;
    check(ime.handle(nullptr,enter)&&ime.bytes.size()==6);
    enter.key.repeat=0;
    check(ime.handle(nullptr,enter)&&ime.active&&ime.bytes.size()==7);
    enter.key.keysym.scancode=SDL_SCANCODE_KP_ENTER;
    check(ime.handle(nullptr,enter)&&ime.bytes.size()==8);
    for(auto scan:navigation){
        auto nav=enter;nav.key.keysym.scancode=scan;
        nav.key.keysym.mod=KMOD_CTRL;
        auto count=ime.bytes.size();
        check(ime.handle(nullptr,nav)&&ime.bytes.size()==count);
        nav.key.keysym.mod=KMOD_NONE;
        check(ime.handle(nullptr,nav)&&ime.bytes.size()==count+1);
    }
    struct {unsigned af=0x401,sp=0x1000,bc=0;} cpu;
    auto map=[](uint16_t a){return a;};
    ram[0x2000]=0xdf;ram[0x2001]=0x0d;
    for(unsigned expected:{0x93,0xfa,0x96,0x7b,0x8c,0xea,0x0d,0x0d,0x1c,0x1d,0x1e,0x1f,0x08}){
        ram[cpu.sp]=1;ram[cpu.sp+1]=0x20;
        check(ime.inkey(cpu,ram,map)&&cpu.bc==expected*256&&ram[cpu.sp]==2&&cpu.af==0x400);
    }
    check(ime.handle(nullptr,key)&&!ime.active);
    check(ime.handle(nullptr,key)&&ime.handle(nullptr,commit));
    ram[0x348]=0;ram[0x349]=0x60;ram[0x34a]=4;
    select();check(!ime.handle(nullptr,key)&&!ime.active&&ime.bytes.empty());
    ram[0x348]=0x3b;ram[0x349]=ram[0x34a]=0;
    select();
    ram[0x2452]=ram[0x2453]=0xc0;
    ime.bytes={0x49,0x82,0xa0};
    check(ime.enqueue_keyboard(ram,false)==0&&ime.bytes.size()==3&&ram[0x2452]==0xc0);
    check(ime.enqueue_keyboard(ram,true)==3&&ime.bytes.empty());
    check(ram[0x2452]==0xc6&&ram[0x2453]==0xc0);
    check(ram[0x8c1]==0&&ram[0x8c2]==0x49&&ram[0x8c3]==0&&ram[0x8c4]==0x82&&ram[0x8c6]==0xa0);
    ram[0x2452]=0xfe;ram[0x2453]=0xc0;ime.bytes={0x41,0x42};
    check(ime.enqueue_keyboard(ram,true)==0&&ime.bytes.size()==2);
    ram[0x2453]=0xc2;
    check(ime.enqueue_keyboard(ram,true)==1&&ime.bytes.size()==1&&ram[0x8ff]==0&&ram[0x8c0]==0x41&&ram[0x2452]==0xc0);
    ram[0x2452]=0xc1;
    check(ime.enqueue_keyboard(ram,true)==0&&ime.bytes.size()==1);
    ram[0x348]=0;
    check(ime.enqueue_keyboard(ram,true)==0&&ime.bytes.size()==1);
    std::cout<<"Shift+Convert, CP932 INKEY, empty Enter, conversion and M25 handover OK\n";
}
