# Runs MIDITEST.TOS with a minimal GEMDOS/BIOS and MIDI at 31250 baud. Usage: emu_tos.py file.TOS keys mode(loop,err,none)
# "keys" must end with ESC, or it waits forever. Example: emu_tos.py MIDITEST.TOS "2 \x1b" loop
import sys,struct
from unicorn import *; from unicorn.m68k_const import *
f=open(sys.argv[1],'rb').read(); keys=list(sys.argv[2].encode().decode('unicode_escape').encode('latin1')); mode=sys.argv[3]
tl=struct.unpack('>I',f[2:6])[0]; B=0x20000
uc=Uc(UC_ARCH_M68K,UC_MODE_BIG_ENDIAN); uc.ctl_set_cpu_model(UC_CPU_M68K_M68030)
uc.mem_map(0,0x100000); uc.mem_write(B,f[28:28+tl]); uc.mem_write(0x8000,b'\0'*256); uc.mem_write(0x9000,struct.pack('>II',0,0x8000))
uc.reg_write(UC_M68K_REG_A7,0x9000)
T=[0.0]; out=[]; rx=[]; scr=[[' ']*82 for _ in range(26)]; inv=[[0]*82 for _ in range(26)]; cur=[0,0,0]; esc=[b'']; snaps=[]; n=[0]; idle=[0]
def con(b):
    for c in b:
        if esc[0]:
            esc[0]+=bytes([c]); e=esc[0]
            if e[1:2]==b'Y':
                if len(e)==4: cur[0]=e[2]-32; cur[1]=e[3]-32; esc[0]=b''
            else:
                k=e[1:2]
                if k==b'E':
                    snaps.append([''.join(r) for r in scr])
                    for r in scr: r[:]=[' ']*82
                    cur[0]=cur[1]=0
                elif k==b'p': cur[2]=1
                elif k==b'q': cur[2]=0
                elif k==b'K': scr[cur[0]][cur[1]:]=[' ']*(82-cur[1])
                esc[0]=b''
        elif c==27: esc[0]=b'\x1b'
        else:
            assert cur[1]<80 and cur[0]<25,(cur,chr(c)); scr[cur[0]][cur[1]]= ('#' if c==32 and cur[2] else chr(c)); cur[1]+=1
def rs(a):
    o=b''
    while True:
        c=uc.mem_read(a,1)
        if c==b'\0': return o
        o+=bytes(c); a+=1
def tick(us): T[0]+=us; uc.mem_write(0x4BA,struct.pack('>I',int(T[0]/5000)))
line=[0.0]
def intr(u,no,ud):
    sp=u.reg_read(UC_M68K_REG_A7); s=bytes(u.mem_read(sp,12)); fn=struct.unpack('>H',s[:2])[0]; d0=0; n[0]+=1; tick(20)
    if no==33:
        if fn==0: u.emu_stop(); return
        if fn==9: con(rs(struct.unpack('>I',s[2:6])[0]))
        elif fn==6:
            tick(4000)
            q=ud['phase']; d0=0
            if keys and (ud['wantkey']()): d0=keys.pop(0)
        elif fn==0x20: d0=0
        elif fn==0x4a: d0=0
        else: raise SystemExit('gemdos %x'%fn)
    elif no==45:
        dev,=struct.unpack('>H',s[2:4])
        if fn==3:
            ch=struct.unpack('>H',s[4:6])[0]&0xff; assert dev==3
            if line[0]>T[0]+320: tick(line[0]-T[0]-320)
            line[0]=max(line[0],T[0])+320; out.append((T[0],ch))
            if mode=='loop' or mode=='err': rx.append((line[0]+300, ch^(1 if mode=='err' and len(out)==1000 else 0)))
        elif fn==1: d0=0xffffffff if rx and rx[0][0]<=T[0] else 0; idle[0]=0 if d0 else idle[0]
        elif fn==2: d0=rx.pop(0)[1]
        else: raise SystemExit('bios %x'%fn)
    else: raise SystemExit('excepcion %d pc %x'%(no,u.reg_read(UC_M68K_REG_PC)))
    u.reg_write(UC_M68K_REG_D0,d0); u.reg_write(UC_M68K_REG_PC,u.reg_read(UC_M68K_REG_PC)+2)
def want():
    t=''.join(scr[22])+''.join(scr[13]); return 'Press a key' in t or 'ESC  Quit' in t or (keys[0]==27 and mode=='mon')
uc.hook_add(UC_HOOK_INTR,intr,{'phase':0,'wantkey':want})
uc.emu_start(B,0,0,400000000)
snaps.append([''.join(r) for r in scr])
if __name__=='__main__':
    for sn in snaps:
        if any(x.strip() for x in sn): print('-'*80); print('\n'.join(x.rstrip() for x in sn[:23]))
    ev=[]; b=[c for _,c in out]; i=0; act=set(); non=0; st=[]
    L={8:2,9:2,0xA:2,0xB:2,0xC:1,0xD:1,0xE:2}
    if mode=='mel':
        while i<len(b):
            c=b[i]; assert c&0x80,('sin estado',i); k=c>>4; a=b[i+1:i+1+L[k]]; assert len(a)==L[k] and all(x<128 for x in a),(i,hex(c),a); t=out[i][0]; i+=1+L[k]; ch=c&15
            if k==9: assert (ch,a[0]) not in act,('repetida',ch,a); act.add((ch,a[0])); non+=1; st.append((t,ch,a[0]))
            if k==8: assert (ch,a[0]) in act,('off sin on',ch,a); act.discard((ch,a[0]))
        print('bytes',len(b),'notes',non,'stuck',act,'length %.1f s'%((out[-1][0]-out[0][0])/1e6))
        print('melody:',' '.join(str(x[2]) for x in st if x[1]==0)[:400])
    print('traps',n[0],'unused keys',keys)
