#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "file_host.h"
#include "storage.h"
#include <windows.h>
#include <bcrypt.h>
#include <cstring>
#include <cwctype>
#include <mutex>
#include <set>

namespace mzfile {
static void os_error(DWORD e=GetLastError()){
    throw Error((e==ERROR_FILE_NOT_FOUND || e==ERROR_PATH_NOT_FOUND)?NotFound:
        (e==ERROR_ACCESS_DENIED || e==ERROR_SHARING_VIOLATION || e==4390 || e==4391 || e==1920 || e==1921)?Denied:
        (e==ERROR_FILE_EXISTS || e==ERROR_ALREADY_EXISTS)?Exists:IoError);
}
static std::wstring wide(const std::string& text){
    require(text.find('\0')==std::string::npos,NameError);if(text.empty())return {};
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0);require(n>0,NameError);
    std::wstring out(size_t(n),0);require(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),&out[0],n)==n,NameError);return out;
}
static Bytes utf8(const std::wstring& text){
    if(text.empty())return {};int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0,nullptr,nullptr);require(n>0,NameError);
    Bytes out(size_t(n),0);require(WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),int(text.size()),reinterpret_cast<char*>(out.data()),n,nullptr,nullptr)==n,NameError);return out;
}
static Info inspect(HANDLE h,bool directory,DWORD volume=0,bool check_volume=false){
    BY_HANDLE_FILE_INFORMATION info{};
    require(GetFileType(h)==FILE_TYPE_DISK,Denied);
    if(!GetFileInformationByHandle(h,&info))os_error();
    require(!(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DEVICE)),Denied);
    require(bool(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)==directory,Denied);
    require(!check_volume || volume==info.dwVolumeSerialNumber,Denied);
    require(directory || info.nNumberOfLinks==1,Denied);require(!info.nFileSizeHigh,Range);
    return Info{info.nFileSizeLow,uint8_t(directory?2:1)};
}
struct NtString {USHORT length,maximum;PWSTR buffer;};
struct NtAttrs {ULONG length;HANDLE root;NtString* name;ULONG attributes;PVOID security,qos;};
struct NtIo {union {LONG status;PVOID pointer;};ULONG_PTR information;};
using NtCreate=LONG(NTAPI*)(PHANDLE,ACCESS_MASK,NtAttrs*,NtIo*,PLARGE_INTEGER,ULONG,ULONG,ULONG,ULONG,PVOID,ULONG);
using NtError=ULONG(WINAPI*)(LONG);
static HANDLE relative(HANDLE parent,const std::wstring& text,bool directory,DWORD volume,
                       DWORD access=0x100081,ULONG disposition=1,ULONG share=3){
    require(text.size()<=32766,NameError);
    NtString s{USHORT(text.size()*2),USHORT((text.size()+1)*2),const_cast<PWSTR>(text.c_str())};
    NtAttrs a{sizeof(NtAttrs),parent,&s,0x1040,nullptr,nullptr};NtIo status{};HANDLE h=nullptr;
    auto module=GetModuleHandleW(L"ntdll.dll");
    auto create=reinterpret_cast<NtCreate>(GetProcAddress(module,"NtCreateFile"));
    auto error=reinterpret_cast<NtError>(GetProcAddress(module,"RtlNtStatusToDosError"));
    require(create && error,NotSupported);
    auto code=create(&h,access,&a,&status,nullptr,0,share,disposition,0x00200020|(directory?1:0x40),nullptr,0);
    if(code<0)os_error(error(code));
    try{inspect(h,directory,volume,true);}catch(...){CloseHandle(h);throw;}return h;
}
static void close_all(std::vector<HANDLE>& handles){for(auto i=handles.rbegin();i!=handles.rend();++i)CloseHandle(*i);handles.clear();}
struct Root::Impl {std::vector<HANDLE> handles;DWORD volume=0;~Impl(){close_all(handles);}};
struct File::Impl {
    std::vector<HANDLE> handles;bool directory=false;DWORD volume=0;
    Bytes buffer=Bytes(65536);size_t offset=0;bool loaded=false,restart=true,finished=false;
    ~Impl(){close_all(handles);}
    HANDLE get()const{return handles.back();}
};
static std::mutex held_roots_mutex;
static std::set<std::wstring> held_roots;
struct RootLock::Impl {
    HANDLE handle=nullptr;std::wstring name;bool owned=false,registered=false;
    ~Impl(){
        if(registered){std::lock_guard<std::mutex> lock(held_roots_mutex);held_roots.erase(name);}
        if(owned)ReleaseMutex(handle);
        if(handle)CloseHandle(handle);
    }
};
RootLock::RootLock(File& root):impl_(new Impl){
    auto ids=root.identity();impl_->name=L"Global\\MZ2500FileWriterV2-"+std::to_wstring(ids[0])+L"-"+std::to_wstring(ids[1]);
    std::lock_guard<std::mutex> lock(held_roots_mutex);
    require(!held_roots.count(impl_->name),Full);
    impl_->handle=CreateMutexExW(nullptr,impl_->name.c_str(),0,SYNCHRONIZE|MUTEX_MODIFY_STATE);
    if(!impl_->handle)os_error();
    auto result=WaitForSingleObject(impl_->handle,0);
    if(result==WAIT_TIMEOUT)throw Error(Full);
    if(result==WAIT_FAILED)os_error();
    require(result==WAIT_OBJECT_0 || result==WAIT_ABANDONED,RecoveryRequired);impl_->owned=true;
    held_roots.insert(impl_->name);impl_->registered=true;
}
RootLock::~RootLock()=default;
File::File(std::unique_ptr<Impl> p):impl_(std::move(p)){}
File::~File()=default;
Root::Root(const std::string& absolute):impl_(new Impl){
    auto text=wide(absolute);for(auto& c:text)if(c==L'/')c=L'\\';
    require(text.size()>=4 && ((text[0]>=L'A' && text[0]<=L'Z') || (text[0]>=L'a' && text[0]<=L'z')) && text.substr(1,2)==L":\\",Denied);
    auto drive=text.substr(0,3);require(GetDriveTypeW(drive.c_str())==DRIVE_FIXED,NotSupported);
    auto h=CreateFileW((L"\\\\?\\"+drive).c_str(),0x100081,3,nullptr,OPEN_EXISTING,0x02200000,nullptr);
    if(h==INVALID_HANDLE_VALUE)os_error();impl_->handles.push_back(h);inspect(h,true);
    BY_HANDLE_FILE_INFORMATION info{};if(!GetFileInformationByHandle(h,&info))os_error();impl_->volume=info.dwVolumeSerialNumber;
    wchar_t filesystem[32]={};if(!GetVolumeInformationByHandleW(h,nullptr,0,nullptr,nullptr,nullptr,filesystem,32))os_error();
    require(_wcsicmp(filesystem,L"NTFS")==0,NotSupported);
    while(text.size()>3 && text.back()==L'\\')text.pop_back();size_t p=3;
    while(p<=text.size()){
        auto q=text.find(L'\\',p);if(q==std::wstring::npos)q=text.size();auto part=text.substr(p,q-p);
        require(!part.empty() && part!=L"." && part!=L".." && part.back()!=L' ' && part.back()!=L'.',Denied);
        for(auto c:part)require(c>=32 && c!=127 && c!=L':',Denied);
        impl_->handles.push_back(relative(impl_->handles.back(),part,true,impl_->volume));
        if(q==text.size())break;p=q+1;
    }
}
Root::~Root()=default;
std::string Root::absolute(){
    auto handle=impl_->handles.back();auto count=GetFinalPathNameByHandleW(handle,nullptr,0,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
    if(!count)os_error();require(count<=32768,Range);std::wstring text(size_t(count)+1,0);
    auto length=GetFinalPathNameByHandleW(handle,&text[0],DWORD(text.size()),FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
    if(!length)os_error();require(length<text.size(),Range);text.resize(length);
    require(text.compare(0,4,L"\\\\?\\")==0,Denied);text.erase(0,4);auto encoded=utf8(text);return std::string(encoded.begin(),encoded.end());
}
std::unique_ptr<File> Root::open(const std::string& name,bool directory){
    auto p=std::unique_ptr<File::Impl>(new File::Impl);p->directory=directory;p->volume=impl_->volume;
    auto text=name=="."?std::wstring():wide(name);size_t start=0;HANDLE parent=impl_->handles.back();
    while(true){
        auto end=text.find(L'/',start);bool last=end==std::wstring::npos;if(last)end=text.size();
        auto h=relative(parent,text.substr(start,end-start),directory || !last,impl_->volume);
        p->handles.push_back(h);parent=h;if(last)break;start=end+1;
    }
    return std::unique_ptr<File>(new File(std::move(p)));
}
void Root::unmanaged(){
    for(auto item:{std::make_pair(".mz2500-file-root",false),std::make_pair(".mz2500-file",true)}){
        try{open(item.first,item.second);}catch(const Error& e){if(e.status==NotFound)continue;throw Error(RecoveryRequired);}
        throw Error(RecoveryRequired);
    }
}
Info File::info(){return inspect(impl_->get(),impl_->directory,impl_->volume,true);}
Bytes File::read(uint32_t offset,uint16_t count){
    require(!impl_->directory,Denied);LARGE_INTEGER position{};position.QuadPart=offset;
    if(!SetFilePointerEx(impl_->get(),position,nullptr,FILE_BEGIN))os_error();
    Bytes out(count);DWORD got=0;if(!ReadFile(impl_->get(),out.data(),count,&got,nullptr))os_error();out.resize(got);return out;
}
bool File::next(Entry& entry){
    require(impl_->directory,Denied);
    while(!impl_->finished){
        if(!impl_->loaded){
            if(!GetFileInformationByHandleEx(impl_->get(),static_cast<FILE_INFO_BY_HANDLE_CLASS>(impl_->restart?15:14),impl_->buffer.data(),DWORD(impl_->buffer.size()))){
                if(GetLastError()==ERROR_NO_MORE_FILES){impl_->finished=true;return false;}os_error();
            }
            impl_->restart=false;impl_->loaded=true;impl_->offset=0;
        }
        auto p=impl_->offset;require(p+68<=impl_->buffer.size(),IoError);
        auto following=u32(impl_->buffer,p),high=u32(impl_->buffer,p+44);
        auto size=u32(impl_->buffer,p+40),attrs=u32(impl_->buffer,p+56),length=u32(impl_->buffer,p+60);
        require(length && !(length&1) && length<=impl_->buffer.size()-p-68,IoError);
        std::wstring name(length/2,0);memcpy(&name[0],impl_->buffer.data()+p+68,length);
        if(following){require(!(following&7) && following>=68+length && following<=impl_->buffer.size()-p,IoError);impl_->offset+=following;}
        else impl_->loaded=false;
        if(name==L"." || name==L".." || (attrs&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DEVICE)))continue;
        auto encoded=utf8(name);std::string text(encoded.begin(),encoded.end());if(internal(text))continue;
        require(!high,Range);entry=Entry{encoded,Info{size,uint8_t((attrs&FILE_ATTRIBUTE_DIRECTORY)?2:1)}};return true;
    }
    return false;
}
static BY_HANDLE_FILE_INFORMATION details(HANDLE h){BY_HANDLE_FILE_INFORMATION s{};
    if(!GetFileInformationByHandle(h,&s))os_error();return s;}
std::vector<uint64_t> File::identity(){auto s=details(impl_->get());
    return {s.dwVolumeSerialNumber,(uint64_t(s.nFileIndexHigh)<<32)|s.nFileIndexLow};}
std::vector<uint64_t> File::stamp(){auto s=details(impl_->get());
    return {s.dwVolumeSerialNumber,(uint64_t(s.nFileIndexHigh)<<32)|s.nFileIndexLow,
        (uint64_t(s.nFileSizeHigh)<<32)|s.nFileSizeLow,
        (uint64_t(s.ftLastWriteTime.dwHighDateTime)<<32)|s.ftLastWriteTime.dwLowDateTime,
        (uint64_t(s.ftCreationTime.dwHighDateTime)<<32)|s.ftCreationTime.dwLowDateTime};}
void File::write(uint32_t offset,const Bytes& data){
    require(!impl_->directory && uint64_t(offset)+data.size()<=0xffffffffu,Range);info();
    LARGE_INTEGER pos{};pos.QuadPart=offset;if(!SetFilePointerEx(impl_->get(),pos,nullptr,FILE_BEGIN))os_error();size_t p=0;
    while(p<data.size()){DWORD n=0;if(!WriteFile(impl_->get(),data.data()+p,DWORD(data.size()-p),&n,nullptr))os_error();
        require(n!=0,IoError);p+=n;}
}
void File::flush(){if(!FlushFileBuffers(impl_->get()))os_error();}
void File::truncate(uint32_t size){FILE_END_OF_FILE_INFO n{};n.EndOfFile.QuadPart=size;
    if(!SetFileInformationByHandle(impl_->get(),FileEndOfFileInfo,&n,sizeof(n)))os_error();}
std::unique_ptr<File> Writer::relative(File& parent,const std::string& name,bool directory,bool create,bool write,bool exclusive){
    require(!name.empty() && name.find('/')==std::string::npos && name.find('\\')==std::string::npos && name!="." && name!="..",Denied);
    auto p=std::unique_ptr<File::Impl>(new File::Impl);p->directory=directory;p->volume=parent.impl_->volume;
    auto h=mzfile::relative(parent.impl_->get(),wide(name),directory,p->volume,write?(directory?0x110081:0xc0110080):0x100081,create?2:1,exclusive?0:3);
    p->handles.push_back(h);return std::unique_ptr<File>(new File(std::move(p)));
}
void Writer::mkdir(File& parent,const std::string& name){relative(parent,name,true,true,false);}
void Writer::erase_directory(){
    directory_.reset();directory_=relative(*anchor_,".mz2500-file",true,false,true);
    require(directory_->identity()==directory_id_,RecoveryRequired);
    FILE_DISPOSITION_INFO disposition{TRUE};
    if(!SetFileInformationByHandle(directory_->impl_->get(),FileDispositionInfo,&disposition,sizeof(disposition)))os_error();
}
void Writer::remove(File& parent,const std::string& name){
    std::unique_ptr<File> f;
    try{f=relative(parent,name,false,false,true,true);}catch(const Error& e){if(e.status==NotFound)return;throw;}
    FILE_DISPOSITION_INFO disposition{TRUE};if(!SetFileInformationByHandle(f->impl_->get(),FileDispositionInfo,&disposition,sizeof(disposition)))os_error();
}
void Writer::rename(File& source_parent,const std::string& source,File& target_parent,
                    const std::string& target,bool replace,bool* renamed){
    auto f=relative(source_parent,source,false,false,true,true);rename_file(*f,target_parent,target,replace,renamed);
}
void Writer::rename_file(File& source,File& target_parent,const std::string& target,bool replace,bool* renamed){
    auto text=wide(target);
    struct Rename {BOOLEAN replace;HANDLE root;ULONG length;WCHAR name[1];};
    Bytes buffer(std::max(sizeof(Rename),offsetof(Rename,name)+text.size()*sizeof(wchar_t)),0);
    auto r=reinterpret_cast<Rename*>(buffer.data());r->replace=replace?TRUE:FALSE;r->root=target_parent.impl_->get();
    r->length=ULONG(text.size()*sizeof(wchar_t));memcpy(r->name,text.data(),r->length);
    using NtSet=LONG(NTAPI*)(HANDLE,NtIo*,PVOID,ULONG,ULONG);
    auto module=GetModuleHandleW(L"ntdll.dll");auto set=reinterpret_cast<NtSet>(GetProcAddress(module,"NtSetInformationFile"));
    auto error=reinterpret_cast<NtError>(GetProcAddress(module,"RtlNtStatusToDosError"));require(set && error,NotSupported);
    NtIo io{};auto result=set(source.impl_->get(),&io,buffer.data(),ULONG(buffer.size()),10);if(result<0)os_error(error(result));
    if(renamed)*renamed=true;
}
void Writer::guard(File& f){
    for(auto h:f.impl_->handles){auto s=details(h);std::vector<uint64_t> id{s.dwVolumeSerialNumber,(uint64_t(s.nFileIndexHigh)<<32)|s.nFileIndexLow};
        require(id!=directory_id_,Denied);}
}
bool Writer::nested()const{return true;}
bool Writer::mutations()const{return true;}
void Writer::mutation_apply(const std::string& key,const Json& record,bool& applied){
    require(writable_,NotWritable);require(key.size()==32 && hex(unhex(key))==key,BadToken);
    auto raw=unhex(record.at("src").string());std::string src(raw.begin(),raw.end());path(raw);auto slash=src.rfind('/');
    auto parent=root_.open(slash==std::string::npos?".":src.substr(0,slash),true);guard(*parent);
    if(record.at("action").string()=="rename_dir"){
        auto raw_dst=unhex(record.at("dst").string());path(raw_dst);
        std::string dst(raw_dst.begin(),raw_dst.end());
        require(src.substr(0,slash+1)==dst.substr(0,dst.rfind('/')+1),Denied);
        auto dir=relative(*parent,src.substr(slash+1),true,false,true,true);
        guard(*dir);
        auto id=dir->identity();const auto& ids=record.at("identity").array;
        require(ids.size()==2 && ids[0].integer()==id[0] && ids[1].integer()==id[1],Conflict);
        rename_file(*dir,*parent,dst.substr(slash+1),false,&applied);
        return;
    }
    auto h=mzfile::relative(parent->impl_->get(),wide(slash==std::string::npos?src:src.substr(slash+1)),false,parent->impl_->volume,0x110081,1,1);
    auto p=std::unique_ptr<File::Impl>(new File::Impl);p->volume=parent->impl_->volume;p->handles.push_back(h);auto file=std::unique_ptr<File>(new File(std::move(p)));guard(*file);
    auto before=file->stamp(),id=file->identity();auto d=digest(*file);const auto& ids=record.at("identity").array;
    require(ids.size()==2 && ids[0].integer()==id[0] && ids[1].integer()==id[1] && record.at("size").integer()==d.size &&
        record.at("sha256").string()==d.sha && file->stamp()==before,Conflict);
    if(record.at("action").string()=="remove")rename_file(*file,*directory_,key+".removed",false,&applied);
    else {auto dst_raw=unhex(record.at("dst").string());std::string dst(dst_raw.begin(),dst_raw.end());path(dst_raw);auto pos=dst.rfind('/');
        auto target=root_.open(pos==std::string::npos?".":dst.substr(0,pos),true);guard(*target);
        rename_file(*file,*target,pos==std::string::npos?dst:dst.substr(pos+1),false,&applied);}
}
void Writer::mutation_cleanup(const std::string& key,const Json& record){
    require(writable_,NotWritable);require(key.size()==32 && hex(unhex(key))==key,BadToken);std::unique_ptr<File> f;
    try{f=relative(*directory_,key+".removed",false,false,true,true);}catch(const Error& e){if(e.status==NotFound)return;throw;}
    auto id=f->identity(),before=f->stamp();auto d=digest(*f);const auto& ids=record.at("identity").array;
    require(ids.size()==2 && ids[0].integer()==id[0] && ids[1].integer()==id[1] && record.at("size").integer()==d.size &&
        record.at("sha256").string()==d.sha && before==f->stamp(),RecoveryRequired);
    FILE_DISPOSITION_INFO disposition{TRUE};if(!SetFileInformationByHandle(f->impl_->get(),FileDispositionInfo,&disposition,sizeof(disposition)))os_error();
}
void Writer::create_directory(const std::string& target){
    require(writable_,NotWritable);path(Bytes(target.begin(),target.end()));auto slash=target.rfind('/');
    auto parent=root_.open(slash==std::string::npos?".":target.substr(0,slash),true);guard(*parent);
    mkdir(*parent,slash==std::string::npos?target:target.substr(slash+1));
}
void Writer::remove_directory(const std::string& target){
    require(writable_,NotWritable);path(Bytes(target.begin(),target.end()));
    auto slash=target.rfind('/');auto parent=root_.open(slash==std::string::npos?".":target.substr(0,slash),true);guard(*parent);
    auto h=mzfile::relative(parent->impl_->get(),wide(slash==std::string::npos?target:target.substr(slash+1)),true,parent->impl_->volume,0x110081);
    auto p=std::unique_ptr<File::Impl>(new File::Impl);p->directory=true;p->volume=parent->impl_->volume;p->handles.push_back(h);
    auto f=std::unique_ptr<File>(new File(std::move(p)));guard(*f);FILE_DISPOSITION_INFO d{TRUE};
    if(!SetFileInformationByHandle(h,FileDispositionInfo,&d,sizeof(d))){if(GetLastError()==ERROR_DIR_NOT_EMPTY)throw Error(NotEmpty);os_error();}
}
uint32_t random32(){uint32_t n=0;while(!n)require(BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&n),sizeof(n),BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0,IoError);return n;}
}
#endif
