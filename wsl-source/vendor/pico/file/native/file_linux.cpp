#ifndef _WIN32
#include "file_host.h"
#include "storage.h"
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/random.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace mzfile {
static void os_error(){
    const int e=errno;
    throw Error(e==ENOENT?NotFound:(e==EACCES || e==EPERM || e==ELOOP || e==EXDEV)?Denied:
                e==EEXIST?Exists:(e==ENOSYS || e==EINVAL)?NotSupported:IoError);
}
static Info inspect(int fd,bool directory){
    struct stat s{};if(fstat(fd,&s))os_error();
    require(directory?S_ISDIR(s.st_mode):(S_ISREG(s.st_mode) && s.st_nlink==1),Denied);
    require(s.st_size>=0 && uint64_t(s.st_size)<=0xffffffff,Range);
    return Info{uint32_t(s.st_size),uint8_t(directory?2:1)};
}
struct Root::Impl {int fd=-1;~Impl(){if(fd>=0)::close(fd);}};
struct File::Impl {
    int fd=-1,parent_fd=-1;std::string leaf;bool directory=false;DIR* iterator=nullptr;
    ~Impl(){if(iterator)closedir(iterator);if(fd>=0)::close(fd);if(parent_fd>=0)::close(parent_fd);}
};
struct RootLock::Impl {int fd=-1;~Impl(){if(fd>=0)::close(fd);}};
RootLock::RootLock(File& root):impl_(new Impl){
    impl_->fd=dup(root.impl_->fd);if(impl_->fd<0)os_error();
    if(flock(impl_->fd,LOCK_EX|LOCK_NB)){if(errno==EWOULDBLOCK || errno==EAGAIN)throw Error(Full);os_error();}
}
RootLock::~RootLock()=default;
File::File(std::unique_ptr<Impl> p):impl_(std::move(p)){}
File::~File()=default;
Root::Root(const std::string& absolute):impl_(new Impl){
    impl_->fd=::open(absolute.c_str(),O_PATH|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(impl_->fd<0)os_error();
    struct statfs fs{};if(fstatfs(impl_->fd,&fs))os_error();require(fs.f_type==0xef53,NotSupported);
    open(".",true);
}
Root::~Root()=default;
std::string Root::absolute(){
    auto name=std::string("/proc/self/fd/")+std::to_string(impl_->fd);char text[4096];
    auto size=readlink(name.c_str(),text,sizeof(text));if(size<0)os_error();require(size<ssize_t(sizeof(text)),Range);
    return std::string(text,size_t(size));
}
std::unique_ptr<File> Root::open(const std::string& relative,bool directory){
    struct How {uint64_t flags,mode,resolve;} how{
        uint64_t(O_RDONLY|O_CLOEXEC|O_NONBLOCK|(directory?O_DIRECTORY:0)),0,0xf};
    auto fd=int(syscall(SYS_openat2,impl_->fd,relative.c_str(),&how,sizeof(how)));if(fd<0)os_error();
    auto p=std::unique_ptr<File::Impl>(new File::Impl);p->fd=fd;p->directory=directory;
    inspect(fd,directory);return std::unique_ptr<File>(new File(std::move(p)));
}
void Root::unmanaged(){
    for(const char* name:{".mz2500-file-root",".mz2500-file"}){
        struct stat s{};if(fstatat(impl_->fd,name,&s,AT_SYMLINK_NOFOLLOW)==0)throw Error(RecoveryRequired);
        if(errno!=ENOENT)os_error();
    }
}
Info File::info(){return inspect(impl_->fd,impl_->directory);}
Bytes File::read(uint32_t offset,uint16_t count){
    require(!impl_->directory,Denied);Bytes bytes(count);ssize_t n;
    do{n=pread(impl_->fd,bytes.data(),count,offset);}while(n<0 && errno==EINTR);
    if(n<0)os_error();
    bytes.resize(size_t(n));return bytes;
}
bool File::next(Entry& entry){
    require(impl_->directory,Denied);
    if(!impl_->iterator){int fd=dup(impl_->fd);if(fd<0)os_error();impl_->iterator=fdopendir(fd);if(!impl_->iterator){::close(fd);os_error();}}
    while(true){
        errno=0;auto* e=readdir(impl_->iterator);if(!e){if(errno)os_error();return false;}
        std::string name=e->d_name;if(name=="." || name==".." || internal(name))continue;
        struct stat s{};if(fstatat(impl_->fd,name.c_str(),&s,AT_SYMLINK_NOFOLLOW))os_error();
        if(!S_ISREG(s.st_mode) && !S_ISDIR(s.st_mode))continue;
        require(s.st_size>=0 && uint64_t(s.st_size)<=0xffffffff,Range);
        entry=Entry{Bytes(name.begin(),name.end()),Info{uint32_t(s.st_size),uint8_t(S_ISDIR(s.st_mode)?2:1)}};return true;
    }
}
std::vector<uint64_t> File::identity(){
    struct stat s{};if(fstat(impl_->fd,&s))os_error();return {uint64_t(s.st_dev),uint64_t(s.st_ino)};
}
std::vector<uint64_t> File::stamp(){
    struct stat s{};if(fstat(impl_->fd,&s))os_error();
    return {uint64_t(s.st_dev),uint64_t(s.st_ino),uint64_t(s.st_size),
        uint64_t(s.st_mtim.tv_sec)*1000000000+uint64_t(s.st_mtim.tv_nsec),
        uint64_t(s.st_ctim.tv_sec)*1000000000+uint64_t(s.st_ctim.tv_nsec)};
}
void File::write(uint32_t offset,const Bytes& data){
    require(!impl_->directory && uint64_t(offset)+data.size()<=0xffffffffu,Range);info();size_t p=0;
    while(p<data.size()){auto n=pwrite(impl_->fd,data.data()+p,data.size()-p,off_t(offset)+off_t(p));
        if(n<0 && errno==EINTR)continue;
        if(n<0)os_error();
        require(n>0,IoError);p+=size_t(n);}
}
void File::flush(){if(fsync(impl_->fd))os_error();}
void File::truncate(uint32_t size){require(!impl_->directory,Denied);if(ftruncate(impl_->fd,size))os_error();}
std::unique_ptr<File> Writer::relative(File& parent,const std::string& name,bool directory,bool create,bool write,bool exclusive){
    require(!name.empty() && name.find('/')==std::string::npos && name!="." && name!="..",Denied);
    struct How {uint64_t flags,mode,resolve;} how{
        uint64_t(O_CLOEXEC|O_NONBLOCK|(write?O_RDWR:O_RDONLY)|(directory?O_DIRECTORY:0)|(create?O_CREAT|O_EXCL:0)),
        uint64_t(create?0600:0),0xf};
    int fd=int(syscall(SYS_openat2,parent.impl_->fd,name.c_str(),&how,sizeof(how)));if(fd<0)os_error();
    auto p=std::unique_ptr<File::Impl>(new File::Impl);p->fd=fd;p->directory=directory;inspect(fd,directory);
    p->parent_fd=fcntl(parent.impl_->fd,F_DUPFD_CLOEXEC,0);if(p->parent_fd<0)os_error();p->leaf=name;
    if(exclusive && flock(fd,LOCK_EX|LOCK_NB)){if(errno==EWOULDBLOCK || errno==EAGAIN)throw Error(Conflict);os_error();}
    return std::unique_ptr<File>(new File(std::move(p)));
}
void Writer::mkdir(File& parent,const std::string& name){
    if(mkdirat(parent.impl_->fd,name.c_str(),0700))os_error();
    parent.flush();
}
void Writer::erase_directory(){
    auto live=root_.open(".mz2500-file",true);require(live->identity()==directory_id_,RecoveryRequired);
    if(unlinkat(anchor_->impl_->fd,".mz2500-file",AT_REMOVEDIR))os_error();
    anchor_->flush();
}
void Writer::remove(File& parent,const std::string& name){
    try{relative(parent,name,false,false,false);}catch(const Error& e){if(e.status==NotFound)return;throw;}
    if(unlinkat(parent.impl_->fd,name.c_str(),0))os_error();
    parent.flush();
}
void Writer::rename(File& source_parent,const std::string& source,File& target_parent,
                    const std::string& target,bool replace,bool* renamed){
    auto f=relative(source_parent,source,false,false,false);
    if(syscall(SYS_renameat2,source_parent.impl_->fd,source.c_str(),target_parent.impl_->fd,target.c_str(),replace?0:1))os_error();
    if(renamed)*renamed=true;
    target_parent.flush();source_parent.flush();
}
void Writer::guard(File& file){require(file.identity()!=directory_id_,Denied);}
bool Writer::nested()const{return true;}
bool Writer::mutations()const{return true;}
static bool same_file(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev && a.st_ino==b.st_ino;}
void Writer::rename_file(File& source,File& target_parent,const std::string& target,bool replace,bool* renamed){
    require(source.impl_->parent_fd>=0 && (!source.impl_->directory || !replace),Denied);
    require(!target.empty() && target.find('/')==std::string::npos && target!="." && target!="..",Denied);
    struct stat opened{},named{};if(fstat(source.impl_->fd,&opened))os_error();
    if(fstatat(source.impl_->parent_fd,source.impl_->leaf.c_str(),&named,AT_SYMLINK_NOFOLLOW))os_error();
    require((source.impl_->directory?S_ISDIR(named.st_mode):(S_ISREG(named.st_mode) && named.st_nlink==1)) && same_file(opened,named),Conflict);
    if(syscall(SYS_renameat2,source.impl_->parent_fd,source.impl_->leaf.c_str(),target_parent.impl_->fd,target.c_str(),replace?0:1))os_error();
    // The journal must retain an uncertain operation even if validation/fsync fails.
    if(renamed)*renamed=true;
    if(fstatat(target_parent.impl_->fd,target.c_str(),&named,AT_SYMLINK_NOFOLLOW))os_error();
    require((source.impl_->directory?S_ISDIR(named.st_mode):(S_ISREG(named.st_mode) && named.st_nlink==1)) && same_file(opened,named),RecoveryRequired);
    target_parent.flush();if(fsync(source.impl_->parent_fd))os_error();
}
static void verify_mutation(File& file,const Json& record,uint16_t status){
    file.info();auto before=file.stamp(),id=file.identity();auto d=digest(file);const auto& ids=record.at("identity").array;
    require(ids.size()==2 && ids[0].integer()==id[0] && ids[1].integer()==id[1] && record.at("size").integer()==d.size &&
        record.at("sha256").string()==d.sha && file.stamp()==before,status);
}
void Writer::mutation_apply(const std::string& key,const Json& record,bool& applied){
    require(writable_,NotWritable);require(key.size()==32 && hex(unhex(key))==key,BadToken);
    auto raw=unhex(record.at("src").string());std::string src(raw.begin(),raw.end());path(raw);auto slash=src.rfind('/');
    auto parent=root_.open(slash==std::string::npos?".":src.substr(0,slash),true);guard(*parent);
    if(record.at("action").string()=="rename_dir"){
        auto raw_dst=unhex(record.at("dst").string());path(raw_dst);
        std::string dst(raw_dst.begin(),raw_dst.end());
        require(src.substr(0,slash+1)==dst.substr(0,dst.rfind('/')+1),Denied);
        auto dir=relative(*parent,src.substr(slash+1),true,false,false,true);
        guard(*dir);
        auto id=dir->identity();const auto& ids=record.at("identity").array;
        require(ids.size()==2 && ids[0].integer()==id[0] && ids[1].integer()==id[1],Conflict);
        rename_file(*dir,*parent,dst.substr(slash+1),false,&applied);
        return;
    }
    auto file=relative(*parent,slash==std::string::npos?src:src.substr(slash+1),false,false,false,true);guard(*file);
    verify_mutation(*file,record,Conflict);
    if(record.at("action").string()=="remove")rename_file(*file,*directory_,key+".removed",false,&applied);
    else {auto dst_raw=unhex(record.at("dst").string());std::string dst(dst_raw.begin(),dst_raw.end());path(dst_raw);auto pos=dst.rfind('/');
        auto target=root_.open(pos==std::string::npos?".":dst.substr(0,pos),true);guard(*target);
        rename_file(*file,*target,pos==std::string::npos?dst:dst.substr(pos+1),false,&applied);}
    // An outside writer cannot silently change the content after preparation.
    verify_mutation(*file,record,Conflict);
}
void Writer::mutation_cleanup(const std::string& key,const Json& record){
    require(writable_,NotWritable);require(key.size()==32 && hex(unhex(key))==key,BadToken);std::unique_ptr<File> file;
    try{file=relative(*directory_,key+".removed",false,false,false,true);}catch(const Error& e){if(e.status==NotFound)return;throw;}
    verify_mutation(*file,record,RecoveryRequired);
    struct stat opened{},named{};if(fstat(file->impl_->fd,&opened))os_error();
    if(fstatat(directory_->impl_->fd,(key+".removed").c_str(),&named,AT_SYMLINK_NOFOLLOW))os_error();
    require(same_file(opened,named),RecoveryRequired);
    if(unlinkat(directory_->impl_->fd,(key+".removed").c_str(),0))os_error();
    directory_->flush();
}
void Writer::create_directory(const std::string& name){
    require(writable_,NotWritable);path(Bytes(name.begin(),name.end()));require(name.find('/')==std::string::npos,NotSupported);
    if(mkdirat(anchor_->impl_->fd,name.c_str(),0755))os_error();
    anchor_->flush();
}
void Writer::remove_directory(const std::string& name){
    require(writable_,NotWritable);path(Bytes(name.begin(),name.end()));require(name.find('/')==std::string::npos,NotSupported);
    if(unlinkat(anchor_->impl_->fd,name.c_str(),AT_REMOVEDIR)){if(errno==ENOTEMPTY || errno==EEXIST)throw Error(NotEmpty);os_error();}
    anchor_->flush();
}
uint32_t random32(){
    uint32_t result=0;
    while(!result){size_t p=0;while(p<sizeof(result)){
        auto n=getrandom(reinterpret_cast<uint8_t*>(&result)+p,sizeof(result)-p,0);
        if(n<0 && errno==EINTR)continue;
        if(n<=0)throw Error(IoError);
        p+=size_t(n);
    }}return result;
}
}
#endif
