#ifndef MZ2500_FILE_HOST_LAUNCH_H
#define MZ2500_FILE_HOST_LAUNCH_H
#include <string>
#include <vector>
namespace mzpico { namespace file {
inline std::vector<std::string> host_base_arguments(const std::string& program,const std::string& base) {
    return {program,"--base",base,"--device-control-v1"};
}
inline std::vector<std::string> host_arguments(const std::string& program,const std::string& root,bool writable) {
    std::vector<std::string> args{program,"--root",root};
    if(writable)args.push_back("--writable");
    args.push_back("--device-control-v1");
    return args;
}
}}
#endif
