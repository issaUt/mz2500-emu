#include "transaction.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <functional>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
using namespace mzfile;
static unsigned checks=0;
static void check(bool value){++checks;if(!value)throw Error(250);}
static void put(const std::string& p,const std::string& s){std::ofstream f(p,std::ios::binary);check(bool(f));f<<s;f.close();check(bool(f));}
static std::string read(const std::string& p){std::ifstream f(p,std::ios::binary);check(bool(f));return std::string(std::istreambuf_iterator<char>(f),{});}
static bool exists(const std::string& p){struct stat s{};return lstat(p.c_str(),&s)==0;}
static void fails(const std::function<void()>& fn,uint16_t status){try{fn();}catch(const Error& e){check(e.status==status);return;}throw Error(251);}
static void idle(const std::string& p){Root root(p);root.unmanaged();check(true);}
static std::string dir(const std::string& base,const std::string& name){auto p=base+"/"+name;check(mkdir(p.c_str(),0700)==0);return p;}
static void done(Transactions& tx,const std::string& src,const std::string* dst){auto key=tx.reserve(7,"linux");tx.mutate(key,7,"linux",src,dst);check(tx.snapshot(key)[16]==4);tx.release(key);}
static void basic(const std::string& base){
    auto p=dir(base,"basic");put(p+"/source","payload");Root root(p);Transactions tx(root,true);std::string dst="dest";
    done(tx,"source",&dst);check(!exists(p+"/source") && read(p+"/dest")=="payload");idle(p);
    done(tx,"dest",nullptr);check(!exists(p+"/dest"));idle(p);
    put(p+"/empty","");done(tx,"empty",nullptr);idle(p);check(!exists(p+"/empty"));
    dir(p,"a");dir(p,"b");put(p+"/a/source","nested");dst="b/dest";done(tx,"a/source",&dst);
    check(!exists(p+"/a/source") && read(p+"/b/dest")=="nested");done(tx,"b/dest",nullptr);idle(p);
    put(p+"/source","preserve source");put(p+"/dest","preserve target");auto key=tx.reserve(7,"linux");dst="dest";
    fails([&]{tx.mutate(key,7,"linux","source",&dst);},Exists);tx.abort(key);tx.release(key);
    check(read(p+"/source")=="preserve source" && read(p+"/dest")=="preserve target");idle(p);
}
static void directory_move(const std::string& base){
    auto p=dir(base,"dir-move");auto parent=dir(p,"p");auto src=dir(parent,"old");
    put(dir(src,"sub")+"/child","payload");dir(parent,"taken");
    check(symlink("old",(parent+"/alias").c_str())==0);
    std::string dst="p/new";
    {
        Root root(p);Transactions tx(root,true);
        auto reject=[&](std::string from,std::string to){
            auto key=tx.reserve(7,"linux");bool failed=false;
            try{tx.mutate(key,7,"linux",from,&to);}catch(const Error&){failed=true;}
            check(failed && tx.snapshot(key)[16]==1);tx.abort(key);tx.release(key);
        };
        reject("p/old","other");reject("p/old","p/taken");reject("p/alias",dst);
        reject("p/old","p/.mz2500-file");reject(".mz2500-file","bad");
        done(tx,"p/old",&dst);
    }
    check(!exists(src) && read(p+"/p/new/sub/child")=="payload");idle(p);
}
static void denied(const std::string& base){
    auto p=dir(base,"denied");put(p+"/source","preserve");Root root(p);Transactions tx(root,true);
    auto check_bad=[&](const std::string& src,uint16_t status){auto key=tx.reserve(7,"linux");fails([&]{tx.mutate(key,7,"linux",src,nullptr);},status);tx.abort(key);tx.release(key);};
    check(symlink("source",(p+"/alias").c_str())==0);check_bad("alias",Denied);
    check(link((p+"/source").c_str(),(p+"/hard").c_str())==0);check_bad("hard",Denied);check(unlink((p+"/hard").c_str())==0);
    dir(p,"folder");check_bad("folder",Denied);check_bad("../source",NameError);check_bad(".mz2500-file/manifest.json",Denied);
    check(read(p+"/source")=="preserve");idle(p);
    Root ro(p);Transactions readonly(ro,false);fails([&]{readonly.mutate(std::string(32,'1'),7,"linux","source",nullptr);},NotWritable);
}
static void races(const std::string& base){
    {auto p=dir(base,"destination-race");put(p+"/source","original");
     {Root root(p);Transactions tx(root,true,[&](const std::string& phase){if(phase=="mutation_prepared")put(p+"/dest","external");});auto key=tx.reserve(7,"linux");std::string dst="dest";
      fails([&]{tx.mutate(key,7,"linux","source",&dst);},Uncertain);check(tx.snapshot(key)[16]==7);}
     {Root root(p);Transactions tx(root,true);check(!tx.busy());}idle(p);check(read(p+"/source")=="original" && read(p+"/dest")=="external");}
    {auto p=dir(base,"source-race");put(p+"/source","original");
     {Root root(p);Transactions tx(root,true,[&](const std::string& phase){if(phase=="mutation_prepared"){check(std::rename((p+"/source").c_str(),(p+"/saved").c_str())==0);put(p+"/source","replacement");}});
      auto key=tx.reserve(7,"linux");fails([&]{tx.mutate(key,7,"linux","source",nullptr);},Uncertain);}
     {Root root(p);Transactions tx(root,true);check(tx.busy());}check(read(p+"/source")=="replacement" && read(p+"/saved")=="original");}
    {auto p=dir(base,"tombstone-race");put(p+"/source","original");std::string key;
     {Root root(p);Transactions tx(root,true,[&](const std::string& phase){if(phase=="mutation_receipt"){auto tomb=p+"/.mz2500-file/"+key+".removed";check(std::rename(tomb.c_str(),(p+"/saved").c_str())==0);put(tomb,"foreign");}});
      key=tx.reserve(7,"linux");fails([&]{tx.mutate(key,7,"linux","source",nullptr);},Uncertain);}
     {Root root(p);Transactions tx(root,true);check(tx.busy());}check(read(p+"/saved")=="original" && read(p+"/.mz2500-file/"+key+".removed")=="foreign");}
}
static void crash(const std::string& base,bool move,const std::string& phase,bool recreate=false){
    auto p=dir(base,std::string(move?"move-":"remove-")+phase+(recreate?"-recreate":""));put(p+"/source","original");
    auto child=fork();check(child>=0);
    if(!child){try{Root root(p);Transactions tx(root,true,[&](const std::string& current){if(current==phase){if(recreate)put(p+"/source","replacement");std::_Exit(77);}});
      auto key=tx.reserve(7,"linux");std::string dst="dest";tx.mutate(key,7,"linux","source",move?&dst:nullptr);std::_Exit(78);}catch(...){std::_Exit(79);}}
    int status=0;check(waitpid(child,&status,0)==child);check(WIFEXITED(status) && WEXITSTATUS(status)==77);
    {Root root(p);Transactions tx(root,true);check(!tx.busy());}idle(p);
    bool applied=phase!="reserved" && phase!="mutation_prepared";
    if(recreate)check(read(p+"/source")=="replacement");else check(exists(p+"/source")==!applied);
    if(move){check(exists(p+"/dest")==applied);if(applied)check(read(p+"/dest")=="original");}
    else check(!exists(p+"/dest"));
    if(!applied)check(read(p+"/source")=="original");
    {Root root(p);Transactions tx(root,true);check(!tx.busy());}idle(p);
}
int main(){try{char pattern[]="/tmp/mzfile-linux-mutations-XXXXXX";auto p=mkdtemp(pattern);check(p);std::string base(p);basic(base);directory_move(base);denied(base);races(base);
    for(bool move:{false,true})for(const char* phase:{"reserved","mutation_prepared","mutation_applied","mutation_before_receipt","mutation_receipt"})crash(base,move,phase);
    crash(base,false,"mutation_cleanup");crash(base,false,"mutation_applied",true);crash(base,true,"mutation_applied",true);
    std::printf("PASS Linux mutation %u checks; fixtures %s\n",checks,base.c_str());return 0;
}catch(const Error& e){std::fprintf(stderr,"FAIL Linux mutation status=%u checks=%u\n",e.status,checks);return e.status;}}
