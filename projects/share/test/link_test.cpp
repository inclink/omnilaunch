// Two real ends of the link on this PC (tools/share_test.sh): pairing with a
// right and wrong code, sessions, altered messages, garbage and silence.
#include "Link.hpp"
#include "X25519.hpp"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <openssl/evp.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <thread>
#include <unistd.h>
using namespace share;
static int lst; static std::uint8_t ba[kMaxBlock], bb[kMaxBlock];
static bool saveOk(const Pairing&){return true;}
static Identity ident(const char*n){Identity i;plat::random(i.id,16);strcpy(i.name,n);return i;}
static int acc(){return ::accept(lst,0,0);}
int main(){
  // The exchange, against OpenSSL's.
  for(int i=0;i<300;i++){std::uint8_t a[32],b[32],pa[32],pb[32],oa[32],k[32],ok[32];plat::random(a,32);plat::random(b,32);size_t n=32;
    auto*A=EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519,0,a,32);auto*B=EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519,0,b,32);
    EVP_PKEY_get_raw_public_key(A,oa,&n);x25519::publicKey(pa,a);x25519::publicKey(pb,b);x25519::multiply(k,a,pb);
    auto*c=EVP_PKEY_CTX_new(A,0);EVP_PKEY_derive_init(c);EVP_PKEY_derive_set_peer(c,B);n=32;EVP_PKEY_derive(c,ok,&n);
    assert(!memcmp(pa,oa,32)&&!memcmp(k,ok,32));EVP_PKEY_CTX_free(c);EVP_PKEY_free(A);EVP_PKEY_free(B);}
  puts("x25519 ok");
  lst=socket(AF_INET,SOCK_STREAM,0);sockaddr_in s{};s.sin_family=AF_INET;s.sin_addr.s_addr=inet_addr("127.0.0.1");bind(lst,(sockaddr*)&s,sizeof s);listen(lst,4);socklen_t L=sizeof s;getsockname(lst,(sockaddr*)&s,&L);
  auto port=ntohs(s.sin_port);auto ip=s.sin_addr.s_addr;
  Identity A=ident("Sala"),B=ident("Cuarto");Pairing P,Q;
  auto pair=[&](std::uint32_t ch,std::uint32_t cj){Outcome oh;Pairing p,q;std::thread t([&]{Socket c(acc());First f;assert(acceptFirst(c,f)&&f.type==Hello);oh=pairHost(c,f,A,ch,p,saveOk);});
    Socket c;assert(c.connect(ip,port,2000));auto oj=pairJoin(c,B,cj,q);t.join();printf("host=%s join=%s\n",outcomeName(oh),outcomeName(oj));
    if(oj==Outcome::Ok){P=p;Q=q;}return std::pair(oh,oj);};
  auto r=pair(123456,123456);assert(r.first==Outcome::Ok&&r.second==Outcome::Ok&&!memcmp(P.key,Q.key,32)&&!strcmp(Q.peer.name,"Sala")&&!strcmp(P.peer.name,"Cuarto"));
  for(auto c:{123457u,0u,999999u,123456u^(1u<<19)}){r=pair(123456,c);assert(r.first==Outcome::BadCode&&r.second==Outcome::BadCode);}
  for(int i=0;i<200;i++){auto c=newCode();assert(c<1000000);}
  auto sess=[&](Pairing pc,Pairing ps,bool speed){Outcome oh=Outcome::Network;std::uint64_t rb=0;bool ok=false;std::thread t([&]{Socket c(acc());First f;if(!acceptFirst(c,f))return;oh=sessionAccept(c,f,A,ps);if(oh==Outcome::Ok&&speed){Msg ty;size_t n;assert(c.recvSecure(ty,bb,kMaxBlock,n)&&ty==SpeedStart);ok=speedReceive(c,bb,nullptr,rb);}});
    Socket c;assert(c.connect(ip,port,2000));auto o=sessionOpen(c,B,pc);std::uint64_t v=0;if(o==Outcome::Ok&&speed)v=speedSend(c,ba,1000,nullptr);c.close();t.join();printf("session srv=%s cli=%s send=%.0fMB/s ok=%d\n",outcomeName(oh),outcomeName(o),v/1e6,ok);return std::tuple(oh,o,v);};
  auto x=sess(Q,P,true);assert(std::get<2>(x)>0);
  Pairing bad=Q;bad.key[3]^=1;x=sess(bad,P,false);assert(std::get<1>(x)==Outcome::Unpaired&&std::get<0>(x)!=Outcome::Ok);
  Pairing none;x=sess(Q,none,false);assert(std::get<1>(x)==Outcome::Unpaired);
  // meeting without a code: the same key on both ends, a session on the same connection
  {Pairing h,j;Outcome oh=Outcome::Network,sh=oh;std::thread t([&]{Socket c(acc());First f;assert(acceptFirst(c,f)&&f.type==Meet);oh=meetHost(c,f,A,h);assert(acceptFirst(c,f)&&f.type==Session);sh=sessionAccept(c,f,A,h);});
   Socket c;assert(c.connect(ip,port,2000));assert(meetJoin(c,B,A.id,j)==Outcome::Ok);assert(sessionOpen(c,B,j)==Outcome::Ok);t.join();
   assert(oh==Outcome::Ok&&sh==Outcome::Ok&&!memcmp(h.key,j.key,32)&&!strcmp(j.peer.name,"Sala")&&!strcmp(h.peer.name,"Cuarto"));}
  {Pairing h,j;std::thread t([&]{Socket c(acc());First f;assert(acceptFirst(c,f));meetHost(c,f,A,h);});Socket c;assert(c.connect(ip,port,2000));assert(meetJoin(c,B,B.id,j)==Outcome::Refused&&!j.valid);t.join();}
  {Pairing j;std::thread t([&]{Socket c(acc());First f;assert(acceptFirst(c,f));refuse(c,Outcome::Refused);});Socket c;assert(c.connect(ip,port,2000));assert(meetJoin(c,B,A.id,j)==Outcome::Refused);t.join();}
  puts("meeting ok");
  // altered frame is refused
  {std::uint8_t a[32]={1},b[32]={2};std::thread t([&]{Socket c(acc());c.secure(a,b);Msg ty;size_t n;assert(!c.recvSecure(ty,bb,kMaxBlock,n));});Socket c;c.connect(ip,port,2000);c.secure(a,b);c.sendSecure(SpeedData,"hola",4);t.join();}
  // garbage and silence
  {std::thread t([&]{Socket c(acc());c.timeoutMs=500;First f;assert(!acceptFirst(c,f));});Socket c;c.connect(ip,port,2000);usleep(700000);t.join();}
  {std::thread t([&]{Socket c(acc());First f;assert(!acceptFirst(c,f));});Socket c;c.connect(ip,port,2000);std::uint8_t g[200];memset(g,255,200);c.sendAll(g,200);t.join();}
  puts("ALL OK");
}
