// Full MIDI chain: ACIA -> falcon_midi -> user_io -> firmware SPI read (user_io.c, UIO_SIO_IN); I2S like audio_i2s.pio
#include "Vtb_midi_top.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
typedef std::vector<uint8_t> V;
Vtb_midi_top*d; double t=0; const double T=1000.0/32.035; int err=0;
// I2S
bool i2s=false; double tb=0,TB=1e9/24000/64/1.0; int ph=0; long fr=0; std::vector<int16_t> L,R; int16_t sl,sr_;
void gen(){ sl=(int16_t)lrint(12000*sin(2*M_PI*440*fr/24000)); sr_=(int16_t)lrint(9000*sin(2*M_PI*1000*fr/24000)); L.push_back(sl); R.push_back(sr_); fr++; }
void i2sstep(){ // 64 half BCKs per frame; data and LRCK change on the falling BCK; LRCK one bit early
  int b=ph>>1; if(!(ph&1)){ if(b==0) gen(); uint32_t w=((uint32_t)(uint16_t)sl<<16)|(uint16_t)sr_; d->sd=w>>(31-b)&1; d->lrck=(b>=15&&b<31); d->bck=0; } else d->bck=1; ph=(ph+1)&63; }
// SPI
int sst=0; double tspi=0; const double HB=1000.0/24/2; V got; long polls=0; double nextpoll=0; int bitp=0; uint8_t shi=0; std::vector<uint8_t> rxb; int nbyte=0; uint8_t txb=0; double gap=400000; int maxgap=0;
bool fw=true;
void spi(){ switch(sst){
 case 0: if(fw&&t>=nextpoll){ d->ss=0; nbyte=0; txb=0x1b; bitp=0; rxb.clear(); sst=1; tspi=t+HB; } break;
 case 1: if(t>=tspi){ d->sck=0; d->mosi=txb>>(7-bitp)&1; sst=2; tspi+=HB; } break;
 case 2: if(t>=tspi){ shi=shi<<1|d->miso; d->sck=1; sst=1; tspi+=HB; if(++bitp==8){ bitp=0; rxb.push_back(shi); nbyte++; txb=0; int n=nbyte-1; bool stop=false;
   if(n>=1){ if(n&1){ static uint8_t f0; if(n==1){ f0=shi; stop=(shi&0x81)!=0x81; if(!stop&&((shi>>1)&7)!=1){printf("channel %d\n",(shi>>1)&7);err++;} } else stop = shi!=f0 || (n>=17); } else got.push_back(shi); }
   if(stop) sst=3; } } break;
 case 3: if(t>=tspi){ d->ss=1; sst=0; polls++; double g=gap*(0.2+1.6*(rand()/(double)RAND_MAX)); static double lg=0; if(t>lg+150e6&&rand()%50==0){ g=70e6; lg=t; } /* leyendo la SD */ nextpoll=t+g; } } }
std::vector<int> ol,orr; bool rec=false; long cyc=0;
void clk(){ d->clk=0; d->eval(); if(i2s) while(t>=tb){ i2sstep(); tb+=TB; } spi(); d->eval(); d->clk=1; d->eval(); t+=T; cyc++; if(rec&&cyc%64==0){ ol.push_back((int16_t)d->out_l); orr.push_back((int16_t)d->out_r);} }
void run(double us){ double e=t+us*1000; while(t<e) clk(); }
void cr(uint8_t v){ d->din=v; d->wr_cr=1; clk(); d->wr_cr=0; clk(); }
V back;
void rx(){ if(d->sr&1){ back.push_back(d->rdr); d->rd_sr=1; clk(); d->rd_sr=0; d->rd_rdr=1; clk(); d->rd_rdr=0; clk(); } }
void send(uint8_t v){ long g=0; while(!(d->sr&2)){ clk(); rx(); if(++g>100000){printf("TDRE does not come\n");exit(1);} } d->din=v; d->wr_tdr=1; clk(); d->wr_tdr=0; clk(); }
void chk(const char*n,const V&a,const V&b){ size_t bad=0; for(size_t i=0;i<a.size()&&i<b.size();i++) bad+=a[i]!=b[i]; bool ok=a==b; if(!ok)err++; printf("%-46s sent %zu, received %zu, different %zu  %s\n",n,a.size(),b.size(),bad,ok?"OK":"BAD"); }
int main(int c,char**v){ Verilated::commandArgs(c,v); d=new Vtb_midi_top; d->pin_rx=1; d->ss=1; d->sck=1; d->bck=d->lrck=d->sd=1; d->reset=1; run(1); d->reset=0; run(100); cr(3); cr(0x15); run(200);
 V s; for(int i=0;i<6000;i++) s.push_back(rand());
 for(auto b:s) send(b); run(100000); chk("Internal: ACIA -> firmware SPI (channel 1)",s,got); if(d->pin_oe){printf("pin driven in Internal\n");err++;}
 got.clear(); back.clear(); d->sel=3; run(500); V s2; for(int i=0;i<1024;i++) s2.push_back(i*37+i/256); for(auto b:s2) send(b); for(int i=0;i<64000;i++){clk();rx();} chk("Loop: OUT -> IN",s2,back); if(got.size()){printf("synthesizer receives in Loop\n");err++;}
 // jacks: cable from J19 to J20
 back.clear(); d->sel=1; run(500); { long g; for(auto b:s2){ while(!(d->sr&2)){ d->pin_rx=d->pin_tx; clk(); rx(); } d->din=b; d->wr_tdr=1; clk(); d->wr_tdr=0; clk(); } for(int i=0;i<64000;i++){ d->pin_rx=d->pin_tx; clk(); rx(); } } chk("Jacks: J19 -> J20 cable",s2,back); d->pin_rx=1; if(!d->pin_oe){printf("pin in high impedance in Jacks\n");err++;} if(got.size())err++;
 // I2S
 d->sel=0; run(100); d->in_l=0; d->in_r=0; i2s=true; tb=t; run(5000); rec=true; size_t n0=L.size(); run(40000); rec=false; size_t n1=L.size();
 int mx=0,mn=0; for(int x:ol){mx=x>mx?x:mx;mn=x<mn?x:mn;} { size_t miss=0,p=0; for(size_t k=n0+3;k<n1-3;k++){ size_t q=p; while(q<ol.size()&&!(ol[q]==L[k]&&orr[q]==R[k])) q++; if(q==ol.size()) miss++; else p=q; } printf("%-46s %zu samples, %zu lost, peak %d %d  %s\n","I2S: 24 kHz stereo",n1-n0-6,miss,mn,mx,miss?"BAD":"OK"); err+=miss!=0; }
 d->in_l=30000; run(3000); ol.clear(); rec=true; run(5000); rec=false; mx=0; mn=99999; for(int x:ol){mx=x>mx?x:mx;mn=x<mn?x:mn;} printf("Mix with 30000: %d .. %d  %s\n",mn,mx,(mx==32767&&mn>17000)?"OK (saturates, no wrap-around)":(err++,"BAD"));
 i2s=false; run(1000); d->in_l=123; ol.clear(); rec=true; run(3000); rec=false; bool q=true; for(int x:ol) q&=x==123||x==30000; q&=ol.back()==123; printf("Clock stopped -> silence: %s\n",q?"OK":(err++,"BAD"));
 ol.clear(); rec=true; for(int i=0;i<400000;i++){ if(rand()%7==0) d->bck=rand()&1; if(rand()%19==0) d->lrck=rand()&1; d->sd=rand()&1; clk(); } rec=false; bool z=true; for(int x:ol) z&=x==123; printf("Floating pins (noise, no jumpers) -> silence: %s\n",z?"OK":(err++,"BAD"));
 printf("ERRORS %d (%ld polls)\n",err,polls); return err!=0; }
