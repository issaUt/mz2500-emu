#include "../stream_protocol.h"
#ifndef _WIN32
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <vector>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
volatile sig_atomic_t stopped=0;
volatile sig_atomic_t child_event=0;
void stop(int){stopped=1;}
void child_exit(int){child_event=1;}
struct Failure {};
void require(bool ok){if(!ok)throw Failure();}
struct Fd {
    int n=-1;
    ~Fd(){if(n>=0)::close(n);}
    void close(){if(n>=0)::close(n);n=-1;}
};
bool transfer(int fd,void* data,size_t size,bool writing){
    auto p=static_cast<unsigned char*>(data);size_t at=0;
    while(at<size && !stopped && !child_event){
        pollfd item{fd,short(writing?POLLOUT:POLLIN),0};int result=poll(&item,1,250);
        if(result<0 && errno==EINTR)continue;
        if(result<0)return false;
        if(!result)continue;
        auto n=writing?write(fd,p+at,size-at):read(fd,p+at,size-at);
        if(n<0 && errno==EINTR)continue;
        if(n<=0)return false;
        at+=size_t(n);
    }
    return at==size;
}
struct Worker {
    pid_t pid=-1;Fd input,output;
    bool alive(){if(pid<=0)return false;int status=0;auto n=waitpid(pid,&status,WNOHANG);if(n==0)return true;if(n==pid)pid=-1;return false;}
    void wait(unsigned millis){for(unsigned i=0;pid>0 && i<millis/20;++i){if(!alive())break;usleep(20000);}}
    ~Worker(){
        input.close();output.close();if(pid<=0)return;
        wait(5000);if(pid>0){kill(pid,SIGTERM);wait(2000);}if(pid>0){kill(pid,SIGKILL);int status;while(waitpid(pid,&status,0)<0 && errno==EINTR){}pid=-1;}
    }
    void start(std::vector<std::string> args){
        int in[2],out[2];require(pipe2(in,O_CLOEXEC)==0);
        if(pipe2(out,O_CLOEXEC)){::close(in[0]);::close(in[1]);throw Failure();}
        input.n=in[1];output.n=out[0];Fd child_in,child_out;child_in.n=in[0];child_out.n=out[1];
        std::vector<char*> argv;for(auto& a:args)argv.push_back(&a[0]);argv.push_back(nullptr);
        pid=fork();require(pid>=0);
        if(!pid){
            prctl(PR_SET_PDEATHSIG,SIGTERM);if(getppid()==1)_exit(126);
            if(dup2(child_in.n,STDIN_FILENO)<0 || dup2(child_out.n,STDOUT_FILENO)<0)_exit(126);
            execv(argv[0],argv.data());_exit(127);
        }
    }
};
struct Endpoint {
    Fd parent,listener;std::string leaf;dev_t device=0;ino_t inode=0;bool bound=false;
    ~Endpoint(){
        if(bound){struct stat s{};if(fstatat(parent.n,leaf.c_str(),&s,AT_SYMLINK_NOFOLLOW)==0 && S_ISSOCK(s.st_mode) && s.st_dev==device && s.st_ino==inode)
            unlinkat(parent.n,leaf.c_str(),0);}
    }
    void bind(const std::string& path){
        require(!path.empty() && path[0]=='/' && path.size()<sizeof(sockaddr_un::sun_path));
        auto slash=path.rfind('/');leaf=path.substr(slash+1);require(!leaf.empty() && leaf!="." && leaf!="..");
        parent.n=open(path.substr(0,slash).c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);require(parent.n>=0);
        struct stat before{};require(fstat(parent.n,&before)==0 && before.st_uid==geteuid() && !(before.st_mode&077));
        listener.n=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);require(listener.n>=0);
        sockaddr_un address{};address.sun_family=AF_UNIX;std::memcpy(address.sun_path,path.c_str(),path.size()+1);
        auto mask=umask(077);int result=::bind(listener.n,reinterpret_cast<sockaddr*>(&address),sizeof(address));umask(mask);require(result==0);
        struct stat s{},after{};require(fstatat(parent.n,leaf.c_str(),&s,AT_SYMLINK_NOFOLLOW)==0 && S_ISSOCK(s.st_mode));
        device=s.st_dev;inode=s.st_ino;bound=true;
        require(stat(path.substr(0,slash).c_str(),&after)==0 && before.st_dev==after.st_dev && before.st_ino==after.st_ino);
        require(listen(listener.n,1)==0);
    }
};
}
int main(int argc,char** argv){
    struct sigaction action{};action.sa_handler=stop;sigemptyset(&action.sa_mask);sigaction(SIGTERM,&action,nullptr);sigaction(SIGINT,&action,nullptr);
    action.sa_handler=child_exit;sigaction(SIGCHLD,&action,nullptr);
    signal(SIGPIPE,SIG_IGN);
    try{
        std::string root,endpoint,helper;bool writable=false;
        for(int i=1;i<argc;++i){std::string a=argv[i];if(a=="--writable"){require(!writable);writable=true;continue;}
            require(i+1<argc);std::string value=argv[++i];if(a=="--root" && root.empty())root=value;
            else if(a=="--socket" && endpoint.empty())endpoint=value;else if(a=="--helper" && helper.empty())helper=value;else throw Failure();}
        require(!root.empty() && !helper.empty() && helper[0]=='/');Endpoint server;server.bind(endpoint);Worker worker;
        std::vector<std::string> args{helper,"--root",root};if(writable)args.push_back("--writable");worker.start(args);
        std::printf("READY private native FILE relay %s\n",endpoint.c_str());std::fflush(stdout);
        while(!stopped){
            pollfd item{server.listener.n,POLLIN,0};auto n=poll(&item,1,250);if(n<0 && errno==EINTR)continue;require(n>=0);
            require(worker.alive());if(!n)continue;Fd peer;peer.n=accept4(server.listener.n,nullptr,nullptr,SOCK_CLOEXEC);if(peer.n<0 && errno==EINTR)continue;require(peer.n>=0);
            ucred credentials{};socklen_t size=sizeof(credentials);require(getsockopt(peer.n,SOL_SOCKET,SO_PEERCRED,&credentials,&size)==0 && credentials.uid==geteuid());
            unsigned char header[2]={0,0};require(transfer(worker.input.n,header,2,true) && transfer(worker.output.n,header,2,false) && !header[0] && !header[1]);
            while(!stopped && transfer(peer.n,header,2,false)){
                size_t count=header[0]|size_t(header[1])<<8;if(count<20 || count>mzpico::file::stream::write_frame_bytes)break;std::vector<unsigned char> frame(count);
                if(!transfer(peer.n,frame.data(),count,false))break;
                require(transfer(worker.input.n,header,2,true) && transfer(worker.input.n,frame.data(),count,true));
                require(transfer(worker.output.n,header,2,false));count=header[0]|size_t(header[1])<<8;require(count>=14 && count<=526);frame.resize(count);
                require(transfer(worker.output.n,frame.data(),count,false));
                if(!transfer(peer.n,header,2,true) || !transfer(peer.n,frame.data(),count,true))break;
            }
            require(stopped || worker.alive());
        }
        return 0;
    }catch(...){if(stopped)return 0;std::fprintf(stderr,"Native FILE relay stopped; no worker respawn\n");return 2;}
}
#endif
