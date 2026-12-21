#ifndef MZ2500_NATIVE_STORAGE_H
#define MZ2500_NATIVE_STORAGE_H
#include "journal.h"

namespace mzfile {
class RootLock {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit RootLock(File& root);
    ~RootLock();
};
class Writer {
    Root& root_;
    bool writable_;
    std::unique_ptr<RootLock> root_lock_;
    std::unique_ptr<File> anchor_,directory_;
    std::vector<uint64_t> directory_id_;
    bool legacy_=false;
    std::unique_ptr<File> relative(File& parent,const std::string& name,bool directory,
                                   bool create,bool write,bool exclusive=false);
    void mkdir(File& parent,const std::string& name);
    void remove(File& parent,const std::string& name);
    void rename(File& source_parent,const std::string& source,File& target_parent,
                const std::string& target,bool replace,bool* renamed=nullptr);
    void ensure_directory();
    void discard_manifest_temps(bool only_temps=false);
    void idle();
    void erase_directory();
    void rename_file(File& source,File& target_parent,const std::string& target,bool replace,bool* renamed);
public:
    Json data;
    Writer(Root& root,bool writable);
    ~Writer();
    void save();
    std::unique_ptr<File> temporary(const std::string& key,bool create=false);
    void cleanup(const std::string& key);
    void publish(const std::string& key,const std::string& target,bool& renamed);
    void guard(File& file);
    bool nested()const;
    void create_directory(const std::string& target);
    void remove_directory(const std::string& target);
    bool mutations()const;
    void validate_target(const std::string& target);
    void mutation_apply(const std::string& key,const Json& record,bool& applied);
    void mutation_cleanup(const std::string& key,const Json& record);
    std::string mutation_probe(const std::string& target,bool removed,const std::string& key,const Json& record);
};
std::string random_key();
struct Digest {uint32_t size;std::string sha;uint32_t crc;};
Digest digest(File& file,uint32_t limit=0xffffffffu);
}
#endif
