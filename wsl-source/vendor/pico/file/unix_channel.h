#ifndef MZ2500_READONLY_FILE_UNIX_CHANNEL_H
#define MZ2500_READONLY_FILE_UNIX_CHANNEL_H
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace mzpico { namespace file {
class UnixChannel {
    int fd_=-1;
    bool connecting_=false;
    std::string path_;
    static bool waiting() { return errno==EAGAIN || errno==EWOULDBLOCK || errno==EINTR; }
public:
    UnixChannel()=default;
    UnixChannel(const UnixChannel&)=delete;
    UnixChannel& operator=(const UnixChannel&)=delete;
    ~UnixChannel() { close(); }
    void configure(const char* path) { close();path_=path?path:""; }
    bool enabled() const { return !path_.empty(); }
    void close() { if(fd_>=0)::close(fd_);fd_=-1;connecting_=false; }
    int connect() {
        if(fd_>=0 && !connecting_) return 1;
        if(fd_<0) {
            sockaddr_un address{};address.sun_family=AF_UNIX;
            if(path_.empty() || path_.size()>=sizeof(address.sun_path)) return -1;
            std::memcpy(address.sun_path,path_.c_str(),path_.size()+1);
            fd_=::socket(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
            if(fd_<0) return -1;
            if(::connect(fd_,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0) return 1;
            if(errno!=EINPROGRESS) { close();return -1; }
            connecting_=true;return 0;
        }
        int error=0;socklen_t size=sizeof(error);
        if(::getsockopt(fd_,SOL_SOCKET,SO_ERROR,&error,&size) || error) { close();return -1; }
        sockaddr_un address{};size=sizeof(address);
        if(::getpeername(fd_,reinterpret_cast<sockaddr*>(&address),&size)) {
            if(errno==ENOTCONN || waiting()) return 0;
            close();return -1;
        }
        connecting_=false;return 1;
    }
    std::ptrdiff_t write(const uint8_t* bytes,std::size_t size) {
        const auto n=::send(fd_,bytes,size,MSG_DONTWAIT|MSG_NOSIGNAL);
        if(n<0 && waiting()) return 0;
        return n>0 ? n : -1;
    }
    std::ptrdiff_t read(uint8_t* bytes,std::size_t size) {
        const auto n=::recv(fd_,bytes,size,MSG_DONTWAIT);
        if(n<0 && waiting()) return 0;
        return n>0 ? n : -1;
    }
};
}}
#endif
