#include "text.h"
#include <algorithm>
#include <cstdio>

namespace mzfile {
#include "text_tables.inc"
template<class T,size_t N> static const T* lookup(const T(&table)[N],uint32_t key){
    auto p=std::lower_bound(table,table+N,key,[](const T& item,uint32_t k){return item.key<k;});
    return p!=table+N && p->key==key?p:nullptr;
}
std::vector<uint32_t> text_points(const std::string& text){
    std::vector<uint32_t> out;
    for(size_t p=0;p<text.size();){uint32_t c=uint8_t(text[p++]);unsigned count=0;uint32_t min=0;
        if(c<128){out.push_back(c);continue;}
        if(c>=0xc2 && c<=0xdf){count=1;min=128;c&=31;}
        else if(c>=0xe0 && c<=0xef){count=2;min=0x800;c&=15;}
        else if(c>=0xf0 && c<=0xf4){count=3;min=0x10000;c&=7;}
        else throw Error(NameError);
        require(count<=text.size()-p,NameError);
        while(count--){auto b=uint8_t(text[p++]);require((b&0xc0)==0x80,NameError);c=(c<<6)|(b&63);}
        require(c>=min && c<=0x10ffff && !(c>=0xd800 && c<=0xdfff),NameError);out.push_back(c);
    }
    return out;
}
std::string text_utf8(uint32_t c){
    require(c<=0x10ffff && !(c>=0xd800 && c<=0xdfff),NameError);std::string out;
    if(c<128)out+=char(c);
    else if(c<0x800){out+=char(0xc0|(c>>6));out+=char(0x80|(c&63));}
    else if(c<0x10000){out+=char(0xe0|(c>>12));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}
    else {out+=char(0xf0|(c>>18));out+=char(0x80|((c>>12)&63));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}return out;
}
std::string casefold(const std::string& text){
    std::string out;for(auto c:text_points(text)){auto p=lookup(casefold_table,c);out+=p?p->value:text_utf8(c);}return out;
}
std::string cp932_decode(const Bytes& bytes){
    std::string out;
    for(size_t i=0;i<bytes.size();){uint32_t n=bytes[i++];auto p=lookup(cp932_decode_table,n);
        if(!p){require(i<bytes.size(),NameError);n=(n<<8)|bytes[i++];p=lookup(cp932_decode_table,n);}
        require(p!=nullptr,NameError);out+=text_utf8(p->value);
    }
    return out;
}
Bytes cp932_encode(const std::string& text,bool replace){
    Bytes out;for(auto c:text_points(text)){auto p=lookup(cp932_encode_table,c);
        if(!p){require(replace,NameError);char b[12];std::snprintf(b,sizeof(b),c<=255?"\\x%02x":c<=0xffff?"\\u%04x":"\\U%08x",unsigned(c));
            std::string s=b;out.insert(out.end(),s.begin(),s.end());continue;}
        if(p->value>255)out.push_back(uint8_t(p->value>>8));
        out.push_back(uint8_t(p->value));}
    return out;
}
bool wildcard(const std::string& pattern,const std::string& name,bool insensitive){
    auto p=text_points(pattern),n=text_points(name);size_t pi=0,ni=0,star=size_t(-1),retry=0;
    auto eq=[&](uint32_t a,uint32_t b){if(insensitive){auto x=lookup(regex_fold_table,a),y=lookup(regex_fold_table,b);a=x?x->value:a;b=y?y->value:b;}return a==b;};
    while(ni<n.size()){
        if(pi<p.size() && p[pi]=='*'){star=pi++;retry=ni;}
        else if(pi<p.size() && (p[pi]=='?' || eq(p[pi],n[ni]))){if(n[ni]=='\n' && p[pi]=='?')return false;++pi;++ni;}
        else if(star!=size_t(-1) && retry<n.size() && n[retry]!='\n'){pi=star+1;ni=++retry;}
        else return false;
    }
    while(pi<p.size() && p[pi]=='*')++pi;
    return pi==p.size();
}
uint8_t suffix_kind(const std::string& name){
    const std::string suffixes[]={".obj",".btx",".bsd",".brd"};auto folded=casefold(name);
    for(uint8_t i=0;i<4;++i){const auto& s=suffixes[i];if(folded.size()>=4 && folded.compare(folded.size()-4,4,s)==0)return uint8_t(i+1);}return 0;
}
void validate_metadata(const Bytes& m,uint32_t expected){
    require(m.size()==16 && m[0]==1 && m[1]<=4 && u16(m,2)==0 && u32(m,8)==expected && u32(m,12)==0);
    require(m[1]!=0 || (u16(m,4)==0 && u16(m,6)==0));
}
}
