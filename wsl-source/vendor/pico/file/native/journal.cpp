#include "journal.h"
#include <algorithm>
#include <limits>

namespace mzfile {
static void valid(bool test){require(test,RecoveryRequired);}
Json Json::number(uint64_t n){Json v(Number);v.text=std::to_string(n);return v;}
Json Json::boolean(bool b){Json v(Boolean);v.text=b?"true":"false";return v;}
uint64_t Json::integer()const{
    valid(type==Number && !text.empty());uint64_t n=0;
    for(char c:text){valid(c>='0' && c<='9');auto digit=uint64_t(c-'0');
        valid(n<=(std::numeric_limits<uint64_t>::max()-digit)/10);n=n*10+digit;}
    return n;
}
bool Json::boolean()const{valid(type==Boolean);return text=="true";}
const std::string& Json::string()const{valid(type==String);return text;}
const Json& Json::at(const std::string& key)const{
    valid(type==Object);auto i=object.find(key);valid(i!=object.end());return i->second;
}
Json& Json::at(const std::string& key){valid(type==Object);auto i=object.find(key);valid(i!=object.end());return i->second;}
Json& Json::operator[](const std::string& key){valid(type==Object);return object[key];}
bool Json::contains(const std::string& key)const{valid(type==Object);return object.count(key)!=0;}
static void utf8(std::string& out,uint32_t c){
    valid(c<=0x10ffff && !(c>=0xd800 && c<=0xdfff));
    if(c<0x80)out+=char(c);
    else if(c<0x800){out+=char(0xc0|(c>>6));out+=char(0x80|(c&63));}
    else if(c<0x10000){out+=char(0xe0|(c>>12));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}
    else {out+=char(0xf0|(c>>18));out+=char(0x80|((c>>12)&63));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}
}
static void check_utf8(const std::string& s){
    for(size_t p=0;p<s.size();){uint32_t c=uint8_t(s[p++]);if(c<128)continue;
        unsigned n=0;uint32_t min=0;
        if(c>=0xc2 && c<=0xdf){n=1;min=128;c&=31;}
        else if(c>=0xe0 && c<=0xef){n=2;min=0x800;c&=15;}
        else if(c>=0xf0 && c<=0xf4){n=3;min=0x10000;c&=7;}
        else valid(false);
        valid(n<=s.size()-p);while(n--){auto b=uint8_t(s[p++]);valid((b&0xc0)==0x80);c=(c<<6)|(b&63);}
        valid(c>=min && c<=0x10ffff && !(c>=0xd800 && c<=0xdfff));
    }
}
class Parser {
    const Bytes& b_;size_t p_=0,nodes_=0;
    void space(){while(p_<b_.size() && (b_[p_]==' ' || b_[p_]=='\r' || b_[p_]=='\n' || b_[p_]=='\t'))++p_;}
    uint8_t take(){valid(p_<b_.size());return b_[p_++];}
    bool eat(char c){if(p_<b_.size() && b_[p_]==uint8_t(c)){++p_;return true;}return false;}
    uint32_t digit4(){uint32_t n=0;for(int i=0;i<4;++i){auto c=take();
        valid((c>='0' && c<='9') || (c>='a' && c<='f') || (c>='A' && c<='F'));
        n=(n<<4)|(c<='9'?c-'0':(c|32)-'a'+10);}return n;}
    std::string string(){
        valid(take()=='"');std::string s;
        while(true){auto c=take();if(c=='"')break;valid(c>=32);
            if(c!='\\')s+=char(c);
            else {auto e=take();switch(e){
                case '"':case '\\':case '/':s+=char(e);break;
                case 'b':s+='\b';break;case 'f':s+='\f';break;case 'n':s+='\n';break;
                case 'r':s+='\r';break;case 't':s+='\t';break;
                case 'u':{auto u=digit4();if(u>=0xd800 && u<=0xdbff){valid(take()=='\\' && take()=='u');
                    auto low=digit4();valid(low>=0xdc00 && low<=0xdfff);u=0x10000+((u-0xd800)<<10)+low-0xdc00;}
                    utf8(s,u);break;}
                default:valid(false);
            }}
            valid(s.size()<=1048576);
        }
        check_utf8(s);return s;
    }
    Json value(unsigned depth){
        valid(depth<=32 && ++nodes_<=100000);space();valid(p_<b_.size());auto c=b_[p_];
        if(c=='"')return Json(string());
        if(c=='{' || c=='['){
            ++p_;bool obj=c=='{';Json result(obj?Json::Object:Json::Array);space();
            if(eat(obj?'}':']'))return result;
            while(true){space();std::string key;
                if(obj){key=string();space();valid(eat(':'));}
                auto part=value(depth+1);
                if(obj)valid(result.object.emplace(key,std::move(part)).second);
                else result.array.push_back(std::move(part));
                space();if(eat(obj?'}':']'))return result;valid(eat(','));
            }
        }
        for(auto literal:{"true","false","null"}){
            std::string s=literal;if(c!=uint8_t(s[0]))continue;
            for(char x:s)valid(take()==uint8_t(x));
            if(s=="null")return Json();
            return Json::boolean(s=="true");
        }
        auto start=p_;eat('-');valid(p_<b_.size());
        if(!eat('0')){valid(b_[p_]>='1' && b_[p_]<='9');while(p_<b_.size() && b_[p_]>='0' && b_[p_]<='9')++p_;}
        if(eat('.')){auto mark=p_;while(p_<b_.size() && b_[p_]>='0' && b_[p_]<='9')++p_;valid(p_>mark);}
        if(eat('e') || eat('E')){if(!eat('+'))eat('-');auto mark=p_;
            while(p_<b_.size() && b_[p_]>='0' && b_[p_]<='9')++p_;
            valid(p_>mark);}
        valid(p_-start<=128);Json result(Json::Number);result.text=std::string(b_.begin()+start,b_.begin()+p_);return result;
    }
public:
    explicit Parser(const Bytes& b):b_(b){}
    Json parse(){valid(b_.size()<=4194304);auto v=value(0);space();valid(p_==b_.size());return v;}
};
Json parse_json(const Bytes& b){return Parser(b).parse();}
static void quoted(std::string& out,const std::string& s){
    check_utf8(s);out+='"';const char* digits="0123456789abcdef";
    for(unsigned char c:s){if(c=='"' || c=='\\'){out+='\\';out+=char(c);}
        else if(c<32){out+="\\u00";out+=digits[c>>4];out+=digits[c&15];}else out+=char(c);}
    out+='"';
}
static void encode(std::string& out,const Json& j,unsigned depth){
    valid(depth<=32);
    switch(j.type){
        case Json::Null:out+="null";break;
        case Json::Boolean:valid(j.text=="true" || j.text=="false");out+=j.text;break;
        case Json::Number:{auto parsed=parse_json(Bytes(j.text.begin(),j.text.end()));valid(parsed.type==Json::Number);out+=j.text;break;}
        case Json::String:quoted(out,j.text);break;
        case Json::Array:{out+='[';bool first=true;for(const auto& i:j.array){if(!first)out+=',';first=false;encode(out,i,depth+1);}out+=']';break;}
        case Json::Object:{out+='{';bool first=true;for(const auto& i:j.object){if(!first)out+=',';first=false;quoted(out,i.first);out+=':';encode(out,i.second,depth+1);}out+='}';break;}
    }
    valid(out.size()<=4194304);
}
Bytes encode_json(const Json& value){std::string out;encode(out,value,0);return Bytes(out.begin(),out.end());}
std::string hex(const Bytes& data){std::string out;const char* d="0123456789abcdef";
    for(auto b:data){out+=d[b>>4];out+=d[b&15];}return out;}
Bytes unhex(const std::string& text){
    valid(!(text.size()&1));Bytes out;int nibble=-1;
    for(unsigned char c:text){valid((c>='0' && c<='9') || (c>='a' && c<='f') || (c>='A' && c<='F'));
        auto d=c<='9'?c-'0':(c|32)-'a'+10;if(nibble<0)nibble=d;else {out.push_back(uint8_t(nibble*16+d));nibble=-1;}}
    return out;
}
uint32_t crc32(const Bytes& data,uint32_t previous){
    uint32_t n=~previous;for(auto b:data){n^=b;for(int i=0;i<8;++i)n=(n>>1)^((0u-(n&1))&0xedb88320u);}return ~n;
}
static uint32_t rotate(uint32_t x,unsigned n){return (x>>n)|(x<<(32-n));}
Sha256::Sha256(){const uint32_t initial[]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};std::copy(initial,initial+8,state_);}
void Sha256::compress(){
    static const uint32_t k[]={
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t w[64];for(unsigned i=0;i<16;++i)w[i]=(uint32_t(block_[i*4])<<24)|(uint32_t(block_[i*4+1])<<16)|(uint32_t(block_[i*4+2])<<8)|block_[i*4+3];
    for(unsigned i=16;i<64;++i){auto a=w[i-15],b=w[i-2];w[i]=w[i-16]+(rotate(a,7)^rotate(a,18)^(a>>3))+w[i-7]+(rotate(b,17)^rotate(b,19)^(b>>10));}
    uint32_t a=state_[0],b=state_[1],c=state_[2],d=state_[3],e=state_[4],f=state_[5],g=state_[6],h=state_[7];
    for(unsigned i=0;i<64;++i){auto t=h+(rotate(e,6)^rotate(e,11)^rotate(e,25))+((e&f)^(~e&g))+k[i]+w[i];
        auto u=(rotate(a,2)^rotate(a,13)^rotate(a,22))+((a&b)^(a&c)^(b&c));h=g;g=f;f=e;e=d+t;d=c;c=b;b=a;a=t+u;}
    state_[0]+=a;state_[1]+=b;state_[2]+=c;state_[3]+=d;state_[4]+=e;state_[5]+=f;state_[6]+=g;state_[7]+=h;
}
void Sha256::update(const Bytes& data){
    require(data.size()<=std::numeric_limits<uint64_t>::max()/8-size_,Range);size_+=data.size();
    for(auto b:data){block_[used_++]=b;if(used_==64){compress();used_=0;}}
}
std::string Sha256::finish(){
    auto bits=size_*8;block_[used_++]=128;if(used_>56){while(used_<64)block_[used_++]=0;compress();used_=0;}
    while(used_<56)block_[used_++]=0;
    for(int i=7;i>=0;--i)block_[used_++]=uint8_t(bits>>(i*8));
    compress();
    Bytes result;for(auto n:state_){result.push_back(uint8_t(n>>24));result.push_back(uint8_t(n>>16));result.push_back(uint8_t(n>>8));result.push_back(uint8_t(n));}return hex(result);
}
}
