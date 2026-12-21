#include "text.h"
#include "journal.h"
#include <iostream>
#include <string>

using namespace mzfile;
int main(){
    size_t checks=0;std::string command,input,expected;unsigned status;
    while(std::cin>>command>>input>>status>>expected){
        uint16_t got=0;Bytes out;
        try{auto raw=input=="-"?Bytes{}:unhex(input);std::string text(raw.begin(),raw.end());
            if(command=="D"){auto s=cp932_decode(raw);out=Bytes(s.begin(),s.end());}
            else if(command=="E")out=cp932_encode(text);
            else if(command=="B")out=cp932_encode(text,true);
            else if(command=="F"){auto s=casefold(text);out=Bytes(s.begin(),s.end());}
            else if(command=="W" || command=="I"){
                auto p=text.find('\0');require(p!=std::string::npos);out={uint8_t(wildcard(text.substr(0,p),text.substr(p+1),command=="I"))};
            }else throw Error(BadRequest);
        }catch(const Error& e){got=e.status;}
        ++checks;if(got!=status || (!got && (out.empty()?"-":hex(out))!=expected)){
            std::cerr<<"FAIL "<<checks<<" "<<command<<" "<<input<<" status="<<got<<" output="<<hex(out)<<" expected="<<expected<<"\n";return 1;}
    }
    if(!std::cin.eof()){std::cerr<<"Malformed test vector\n";return 2;}
    std::cout<<"PASS "<<checks<<" text checks\n";return 0;
}
