#include "Vtop.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
static Vtop*d; static std::vector<uint8_t> mem(16<<20); static long cyc; double sc_time_stamp(){return cyc;}
static int XF=19, ENG=50, POLL=6, LAT=11, MODO=0, TR=0; static long tr0;
// lyra: state machine with REQ/ACK transfers
struct Op{bool w; uint16_t v;}; static std::vector<Op> q; static size_t qi; static std::vector<uint16_t> rd; static bool pend; static long tnext; static int req;
static int ph; static int pk(){static int p=getenv("PK")?1:0; return p;} static uint16_t seen; static uint16_t hb; static long thb; static long tserv,tfin; static long nserv,sserv;
static void W(uint16_t v){q.push_back({true,v});} static void R(){q.push_back({false,0});}
static bool run(){ // true if the queue is done
  if(pend){ if(d->pi_ack==req){ if(!q[qi].w) rd.push_back(d->pi_d_o); pend=false; qi++; } else return false; }
  if(qi>=q.size()) {q.clear();qi=0;return true;}
  if(cyc<tnext) return false; tnext=cyc+XF; d->pi_wr=q[qi].w; d->pi_d_i=q[qi].v; req^=1; d->pi_req=req; pend=true; return false; }
static uint16_t cmd,kind; static int nout;
static void lyra(){
  switch(ph){
  case 0: if(cyc<3000) return; rd.clear(); W(0xB002);W(4);W(0xB000);W(0x4650); W(0xB001);W(++hb); ph=1; break;
  case 1: if(run()){ thb=cyc+320000; ph=2; if(cyc>600000) mem[0x2002]=1;} break;
  case 2: if(d->pi_irq){ if(getenv("GL")&&tr0) printf("gap %ld @%ld\n",cyc-tfin,cyc-tr0); tserv=cyc; rd.clear(); if(pk()){W(0xE000);R();R();} else {W(0xC080); for(int i=0;i<7;i++)R();} ph=3; } else if(cyc>thb){W(0xB001);W(++hb);ph=1;} break;
  case 3: if(run()){ uint16_t s=rd[0]; kind=rd[1]; cmd=rd[2]; if(pk()){kind=rd[0]>>13;cmd=rd[1];} int cls=cmd>>13; int n=0; static const int sz[8]={2,2,6,6,1,4,1,0}; if(kind==1&&(cls==2)) n=pk()?sz[(cmd>>10)&7]:(rd[4]+1)/2+1; seen=s; nout= (kind==1&&cls==3)? (((cmd>>10)&7)==2?6:2):0; for(int i=0;i<n;i++)R(); ph=4; } break;
  case 4: if(run()){ if(getenv("VER")&&tr0){ static int k=0; if((cmd>>13)==2&&k++<60&&(k<6||k>40)&&(k<46)) {printf("cmd %04x data",cmd); for(size_t i=pk()?2:7+(1);i<rd.size();i++)printf(" %04x",rd[i]); printf("\n");} } tnext=cyc+ENG; ph=5; if(nout){W(0xD108);W(nout);for(int i=0;i<nout;i++)W(0x1234+0x1111*i);} if(pk()) W(0xF000); else {W(0xB100); W((seen&15)<<12);}} break;
  case 5: if(run()){ if(getenv("GL")&&tr0) printf("serv %ld ",cyc-tserv); tfin=cyc; nserv++; sserv+=cyc-tserv; ph=2; } break; }
}
static int vueltas=0; static long rst_at=0,rst_len=3000; static int getmode=1; /*RSTAT*/
int main(int c,char**v){ Verilated::commandArgs(c,v); if(getenv("RSTAT"))rst_at=atol(getenv("RSTAT")); if(getenv("RSTLEN"))rst_len=atol(getenv("RSTLEN")); if(getenv("MBMODE"))getmode=atoi(getenv("MBMODE")); if(getenv("XF"))XF=atoi(getenv("XF")); if(getenv("ENG"))ENG=atoi(getenv("ENG")); if(getenv("LAT"))LAT=atoi(getenv("LAT")); int turbo=getenv("TURBO")?atoi(getenv("TURBO")):1; if(getenv("TR"))TR=atoi(getenv("TR"));
 d=new Vtop; FILE*f=fopen("s/p.bin","rb"); fread(&mem[0xE00000],1,65536,f); fclose(f);
 d->turbo=turbo; long t0=0; int last=0; int beats=0; long tb=0; uint32_t ra=0; int wbusy=0; const char*nm[]={"","FADD","FMOVE.L D7,FP0","FMOVE.X FP0,(A4)","FMOVE.L FP1,D0","FMUL.D (A4)","FNOP"};
 for(cyc=0;cyc<3000000;cyc++){
  d->por=cyc<20; d->cold=cyc<60; d->reset=cyc<100; if(rst_at&&tr0){ long r=cyc-tr0-rst_at; if(r>=0&&r<rst_len) {d->reset=1; d->cold=1;} } 
#ifdef V5
 d->mbrst=getmode?d->por:(d->reset||d->por);
#endif
 d->pi_wr=d->pi_wr;
  d->clk=0; d->eval();
  // inputs after the previous edge
  bool rdq=d->DDRAM_RD&&!d->DDRAM_BUSY, wrq=d->DDRAM_WE&&!d->DDRAM_BUSY; uint32_t a=(d->DDRAM_ADDR&0x1FFFFF)<<3; uint64_t di=d->DDRAM_DIN; int be=d->DDRAM_BE, bc=d->DDRAM_BURSTCNT;
  d->clk=1; d->eval();
  d->DDRAM_DOUT_READY=0;
  if(wrq){ for(int i=0;i<8;i++) if(be>>i&1) mem[a+i]=di>>(8*i); wbusy=6; d->DDRAM_BUSY=1; if(a==0x2000&&(be&3)){ int m=mem[0x2000]<<8|mem[0x2001]; if(m<16&&m!=last){ if(last) printf("%-18s %6.2f us  Lyra service %5.2f us\n",nm[last],(cyc-t0)/40.0/32.035,nserv?sserv/(double)nserv/32.035:0.); last=m; t0=cyc; nserv=sserv=0; if(m==1&&!tr0)tr0=cyc; if(m==1)vueltas++; if(m==7){ if(getenv("VER")){printf("D0 saved %02x%02x%02x%02x  (A4) ",mem[0x2010],mem[0x2011],mem[0x2012],mem[0x2013]); for(int i=0;i<12;i++)printf("%02x",mem[0x3000+i]); printf("\n");} return 0;} } else if(!last) printf("starts %d @%ld\n",m,cyc); } }
  else if(rdq){ ra=a; beats=bc; tb=cyc+LAT; d->DDRAM_BUSY=1; }
  else if(beats&&cyc>=tb){ uint64_t x=0; for(int i=0;i<8;i++) x|=(uint64_t)mem[ra+i]<<(8*i); d->DDRAM_DOUT=x; d->DDRAM_DOUT_READY=1; ra+=8; tb=cyc+(1); if(!--beats) d->DDRAM_BUSY=0; }
  if(wbusy&&!--wbusy) d->DDRAM_BUSY=0;
 { static long w=0; static int byv=0; if(d->o_d3&&!d->o_d3ack){ if(!w){w=cyc;byv=0;} if(d->o_owner==0&&d->o_ast) byv++; } else if(w){ if(getenv("WAITS")&&tr0&&cyc-w>25) printf("d3 waits %ld cycles (%d with video), @%ld\n",cyc-w,byv,w-tr0); w=0; } }
  lyra(); d->eval();
  if(TR&&tr0&&cyc>tr0+3000&&cyc<tr0+3000+TR){ static int pst=-1; if(d->o_st!=pst||d->o_cpreq||d->o_cpack||d->o_d3ack){ printf("%5ld st%2d dst%d busy%d gap%2d %s%s off%02x ack%d rd%04x resp%04x d3%d/%d irq%d ph%d\n",cyc-tr0-3000,d->o_st,d->o_dst,d->o_busy,d->o_gap,d->o_cpreq?"REQ":"   ",d->o_cpwe?"w":"r",d->o_cpoff,d->o_cpack,d->o_cprd>>16,d->o_resp,d->o_d3,d->o_d3ack,d->pi_irq,ph); pst=d->o_st; } }
  if(getenv("DBG")&&cyc%1500000==0) printf("@%ld ph%d st%d d3 %d/%d busy%d irq%d vid%d ast%d own%d\n",cyc,ph,d->o_st,d->o_d3,d->o_d3ack,d->o_busy,d->pi_irq,d->o_vid,d->o_ast,d->o_owner); if(getenv("DBG")&&d->o_d3ack&&cyc<700000){static int n=0; if(n++<14) printf("ack @%ld st%d\n",cyc,d->o_st);}
 } printf("ended before finishing, last mark %d\n",last); return 1; }
