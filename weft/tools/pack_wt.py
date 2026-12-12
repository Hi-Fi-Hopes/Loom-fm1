import re,sys,numpy as np
src=open(sys.argv[1]).read()
T,M,F,N=16,6,8,256
body=src[src.index('WT[WT_TABLES][WT_MIPS][WT_FRAMES][WT_N] = {'):]
body=body[body.index('{'):]
nums=np.array([int(x) for x in re.findall(r'-?\d+',body[:body.index(';')])],dtype=np.int64)
assert nums.size==T*M*F*N, nums.size
W=nums.reshape(T,M,F,N)
H=[128,64,32,16,8,4]
LEN=[256,256,128,64,32,16]
mx=0
out=[]
for t in range(T):
  for f in range(F):
    row=[]
    for m in range(M):
      x=W[t,m,f].astype(float); X=np.fft.rfft(x)
      if LEN[m]<N:
        mx=max(mx,np.abs(X[LEN[m]//2:]).max()/max(np.abs(X).max(),1))
        Y=X[:LEN[m]//2+1].copy(); Y[-1]=0
        y=np.fft.irfft(Y,LEN[m])*LEN[m]/N
      else: y=x
      row+=list(np.clip(np.round(y),-32768,32767).astype(int))
    out.append(row)
print("max energy above the kept band (rel):",mx,file=sys.stderr)
off=[0];[off.append(off[-1]+l) for l in LEN]
with open(sys.argv[2],'w') as o:
  o.write("/* weft/tools: the wavetables packed (tools/pack_wt.py from ../wavetables.h): each darker copy only as long as\n * its harmonics need (4 samples or more a harmonic); the same sound in about half the flash */\n")
  hdr=src[:src.index('static const int16_t WT[')].split('\n',1)[1]
  o.write(hdr)
  o.write("#define WTP_LEN %d\n"%off[-1])
  o.write("static const uint16_t WTP_OFF[WT_MIPS] = {%s};\n"%", ".join(map(str,off[:-1])))
  o.write("static const uint8_t WTP_SHIFT[WT_MIPS] = {%s};\n"%", ".join(str(int(np.log2(l))) for l in LEN))
  o.write("static const int16_t WTP[WT_TABLES][WT_FRAMES][WTP_LEN] = {\n")
  for t in range(T):
    o.write("{\n")
    for f in range(F):
      r=out[t*F+f]; o.write("{"+",".join(map(str,r))+"},\n")
    o.write("},\n")
  o.write("};\n")
