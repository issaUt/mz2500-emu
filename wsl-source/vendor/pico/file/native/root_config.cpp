#include "root_config.h"
#include "transaction.h"
#include "text.h"
#include <algorithm>
namespace mzfile {
namespace ctrl=mzpico::control;
static ctrl::Code path_error(uint16_t code){
    switch(code){
    case NotFound:return ctrl::PathNotFound;
    case Denied:return ctrl::PathDenied;
    case NameError:case BadRequest:case Range:return ctrl::PathInvalid;
    case NotSupported:return ctrl::PathUnsupported;
    case Full:return ctrl::Busy;
    default:return ctrl::IoError;
    }
}
static std::string resolve_root(std::string base,std::string relative){
    require(!relative.empty() && relative[0]!='/' && relative[0]!='\\',NameError);
    for(auto point:text_points(relative))require(point>=32 && point!=127 && point!=':' && point!='*' && point!='?',NameError);
    std::replace(base.begin(),base.end(),'\\','/');std::replace(relative.begin(),relative.end(),'\\','/');
    std::string prefix;
#ifdef _WIN32
    require(base.size()>=3 && base[1]==':' && base[2]=='/' && ((base[0]>='A' && base[0]<='Z') || (base[0]>='a' && base[0]<='z')),NameError);
    prefix=base.substr(0,3);base.erase(0,3);
#else
    require(!base.empty() && base[0]=='/',NameError);prefix="/";base.erase(0,1);
#endif
    std::vector<std::string> parts;
    auto append=[&](const std::string& text){
        size_t at=0;while(at<=text.size()){
            auto end=text.find('/',at);if(end==std::string::npos)end=text.size();auto part=text.substr(at,end-at);
            if(part==".."){require(!parts.empty(),NameError);parts.pop_back();}
            else if(!part.empty() && part!=".")parts.push_back(part);
            if(end==text.size())break;
            at=end+1;
        }
    };
    append(base);append(relative);std::string out=prefix;
    for(const auto& part:parts){if(out.back()!='/')out+='/';out+=part;}
    require(out.size()<=4096,Range);
#ifdef _WIN32
    std::replace(out.begin(),out.end(),'/','\\');
#endif
    return out;
}
struct FileRuntime::Impl {
    struct Context {std::unique_ptr<Root> root;std::unique_ptr<Transactions> tx;};
    struct Setting {
        std::string path;Bytes encoded;bool writable=false,ready=false;ctrl::Code error=ctrl::Ok;uint32_t generation=0;
    };
    std::string base;
    std::unique_ptr<Context> context;
    std::unique_ptr<Session> session;
    Setting selected,attempt;
    Bytes stage;uint32_t stage_owner=0,stage_token=0,next_token=1;uint16_t stage_total=0;
    uint32_t token(){auto value=next_token;if(value)++next_token;return value;}
    void clear_stage(){stage.clear();stage_owner=stage_token=0;stage_total=0;}
    bool idle()const{return !session->busy() && (!context || (context->tx && !context->tx->busy()));}
    static uint32_t values(const Setting& s,bool trial){return (s.writable?1u:0u)|(s.ready?2u:0u)|(trial?4u:0u)|(uint32_t(s.error)<<16);}
    Bytes result(const Bytes& b,ctrl::Code code,const Setting& s,bool trial){return ctrl::response(b,code,ctrl::BackendReady,s.generation,values(s,trial));}
    ctrl::Code select(const std::string& input,bool writable,bool absolute=false,bool recover_same_root=false){
        Setting proposed;proposed.writable=writable;proposed.generation=token();
        if(!proposed.generation)return ctrl::Exhausted;
        try{proposed.path=absolute?input:resolve_root(base,input);}
        catch(const Error& e){proposed.error=path_error(e.status);attempt=std::move(proposed);return attempt.error;}
        try{proposed.encoded=cp932_encode(proposed.path);}
        catch(const Error&){proposed.path.clear();proposed.error=ctrl::PathEncoding;attempt=std::move(proposed);return attempt.error;}
        try{
            auto candidate=std::unique_ptr<Context>(new Context);candidate->root.reset(new Root(proposed.path));
            proposed.path=candidate->root->absolute();
            try{proposed.encoded=cp932_encode(proposed.path);}
            catch(const Error&){proposed.path.clear();proposed.encoded.clear();proposed.error=ctrl::PathEncoding;attempt=std::move(proposed);return attempt.error;}
            const bool same_root=context && context->root->open(".",true)->identity()==candidate->root->open(".",true)->identity();
            require(!recover_same_root || same_root,Full);
            bool same=same_root && context->tx && selected.writable==writable;
            if(!same){
                // The readonly store pins the private journal directory on
                // Windows. Close it before recovery can remove that directory.
                if(recover_same_root){session->rebind(nullptr,nullptr);context->tx.reset();}
                try{candidate->tx.reset(new Transactions(*candidate->root,writable));}
                catch(...){
                    if(recover_same_root){
                        try{
                            context->tx.reset(new Transactions(*context->root,false));
                            session->rebind(context->root.get(),context->tx.get());
                        }catch(...){selected.ready=false;selected.error=ctrl::IoError;}
                    }
                    throw;
                }
            }
            proposed.ready=true;Setting next=proposed;
            if(!same){session->rebind(candidate->root.get(),candidate->tx.get());context.swap(candidate);}
            selected=std::move(next);attempt=std::move(proposed);return ctrl::Ok;
        }catch(const Error& e){proposed.error=path_error(e.status);attempt=std::move(proposed);return attempt.error;}
    }
    explicit Impl(const std::string& root,const std::string& initial,bool writable):base(root),session(new Session(static_cast<Root*>(nullptr))){
        select(initial,writable);if(!context)selected=attempt;
    }
    Bytes manage(const ctrl::Request& r,const Bytes& b){
        auto reply=[&](ctrl::Code code,uint32_t t=0,uint32_t a=0,uint32_t n=0){return ctrl::response(b,code,ctrl::BackendReady,t,a,n);};
        if(r.target!=0x4649)return reply(ctrl::Unsupported);
        if(r.operation==ctrl::FileConfigRead){
            if(r.owner || r.arg1>1 || (r.arg0 && !r.token))return reply(ctrl::BadRequest);
            const auto& value=r.arg1?attempt:selected;
            if(r.token && r.token!=value.generation)return reply(ctrl::StaleSnapshot);
            if(r.arg0>value.encoded.size())return reply(ctrl::BadRequest);
            auto end=std::min(value.encoded.size(),size_t(r.arg0)+ctrl::max_name_size);bool more=end<value.encoded.size();
            return ctrl::response(b,ctrl::Ok,uint8_t(ctrl::BackendReady|(more?ctrl::More:0)),value.generation,values(value,r.arg1!=0),uint32_t(value.encoded.size()),more?uint32_t(end):UINT32_MAX,Bytes(value.encoded.begin()+r.arg0,value.encoded.begin()+end));
        }
        if(r.operation<ctrl::FileRootStage || r.operation>ctrl::FileStageCancel)return reply(ctrl::Unsupported);
        if(!r.owner)return reply(ctrl::BadRequest);
        if(r.operation==ctrl::FileStageCancel){
            if(r.arg0 || r.arg1)return reply(ctrl::BadRequest);
            if(stage_token && stage_owner!=r.owner)return reply(ctrl::NotOwner);
            if(stage_token && stage_token!=r.token)return reply(ctrl::StaleToken);
            clear_stage();return reply(ctrl::Ok);
        }
        const bool blocked=!idle();
        // A readonly restart must be able to acquire the SAME root for explicit
        // journal recovery. Never rebind a live session or select another path.
        const bool recovery_enable=r.operation==ctrl::FileConfigApply && !r.token && !r.arg1 &&
            r.arg0==1 && !selected.writable && !stage_token && !session->busy() && context;
        if(blocked && !recovery_enable)return reply(ctrl::Busy);
        if(r.operation==ctrl::FileRootStage){
            auto count=b.size()-ctrl::request_size;
            if(!count || count>100 || !r.arg1 || r.arg1>1024 || size_t(r.arg0)+count>r.arg1)return reply(ctrl::BadRequest);
            if(stage_token && stage_owner!=r.owner)return reply(ctrl::NotOwner);
            if(!r.token){
                if(stage_token)return reply(ctrl::Busy);
                if(r.arg0)return reply(ctrl::BadRequest);
                auto fresh=token();if(!fresh)return reply(ctrl::Exhausted);stage_token=fresh;stage_owner=r.owner;stage_total=r.arg1;
            }else if(!stage_token || stage_token!=r.token)return reply(ctrl::StaleToken);
            if(stage_total!=r.arg1 || stage.size()!=r.arg0)return reply(ctrl::BadRequest);
            stage.insert(stage.end(),b.begin()+ctrl::request_size,b.end());return reply(ctrl::Ok,stage_token,uint32_t(stage.size()),stage_total);
        }
        if(r.arg1 || (r.arg0!=0 && r.arg0!=1 && r.arg0!=65535))return reply(ctrl::BadRequest);
        const bool writable=r.arg0==65535?selected.writable:r.arg0!=0;
        std::string input;bool absolute=false;
        if(r.token){
            if(stage_owner!=r.owner && stage_token)return reply(ctrl::NotOwner);
            if(!stage_token || stage_token!=r.token)return reply(ctrl::StaleToken);
            if(stage.size()!=stage_total)return reply(ctrl::BadRequest);
            try{input=cp932_decode(stage);}catch(const Error&){
                Setting failed;failed.writable=writable;failed.generation=token();if(!failed.generation)return reply(ctrl::Exhausted);
                failed.error=ctrl::PathEncoding;attempt=std::move(failed);clear_stage();return result(b,attempt.error,attempt,true);
            }
        }else {if(stage_token)return reply(ctrl::Busy);input=selected.path;absolute=true;}
        const auto code=select(input,writable,absolute,blocked && recovery_enable);if(code==ctrl::Exhausted)return reply(code);
        clear_stage();return result(b,code,code==ctrl::Ok?selected:attempt,code!=ctrl::Ok);
    }
};
FileRuntime::FileRuntime(const std::string& base,const std::string& initial,bool writable):impl_(new Impl(base,initial,writable)){}
FileRuntime::~FileRuntime()=default;
bool FileRuntime::idle()const{return impl_->idle();}
const char* FileRuntime::diagnostic_stage()const{return impl_->session->diagnostic_stage();}
void FileRuntime::reset_session(){impl_->clear_stage();impl_->session.reset(new Session(impl_->context && impl_->context->tx?impl_->context->root.get():nullptr,impl_->context?impl_->context->tx.get():nullptr));}
Bytes FileRuntime::process(const Bytes& frame){return impl_->session->process(frame);}
Bytes FileRuntime::manage(const ctrl::Request& request,const Bytes& bytes){return impl_->manage(request,bytes);}
}
