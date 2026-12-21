#ifndef MZ2500_NATIVE_ROOT_CONFIG_H
#define MZ2500_NATIVE_ROOT_CONFIG_H
#include "file_host.h"
#include "../../device_control.h"
namespace mzfile {
class FileRuntime {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit FileRuntime(const std::string& base,const std::string& initial="SHARE",bool writable=false);
    ~FileRuntime();
    bool idle()const;
    const char* diagnostic_stage()const;
    void reset_session();
    Bytes process(const Bytes& frame);
    Bytes manage(const mzpico::control::Request& request,const Bytes& bytes);
};
}
#endif
