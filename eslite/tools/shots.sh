#!/bin/bash
# Work container: the pictures of a played script (BMP, 15 bit) as one PNG sheet, build/shots/SCRIPT/sheet.png.   shots.sh SCRIPTNAME [columns=2] [full] [names...]
D=/work/eslite/build/shots/$1; C=${2:-2}; shift 2 2>/dev/null || shift $#; cd $D || exit 1
python3 - "$C" "$@" <<'PY'
import sys,glob,array,zlib,struct
cols=int(sys.argv[1]); a=sys.argv[2:]; full='full' in a; names=[n if n.endswith('.bmp') else n+'.bmp' for n in a if n!='full'] or sorted(glob.glob('*.bmp')); k=1 if full else 2
up=bytes((v<<3|v>>2) for v in range(32)); tiles=[]
for n in names:                                    # half size: the mean of 2 x 2 points
    p=array.array('H',open(n,'rb').read()[54:54+960000]); t=[]
    for y in range(599,-1,-k):
        r=p[y*800:y*800+800]; row=bytearray(2400//k)
        if k==1:
            row[0::3]=bytes(up[v>>10&31] for v in r); row[1::3]=bytes(up[v>>5&31] for v in r); row[2::3]=bytes(up[v&31] for v in r)
        else:
            q=p[(y-1)*800:(y-1)*800+800]; z=list(zip(r[0::2],r[1::2],q[0::2],q[1::2]))
            for c,s in ((0,10),(1,5),(2,0)): row[c::3]=bytes((up[i>>s&31]+up[j>>s&31]+up[l>>s&31]+up[m>>s&31])>>2 for i,j,l,m in z)
        t.append(bytes(row))
    tiles.append(t)
w,h=800//k,600//k; rows=-(-len(tiles)//cols); black=bytes(w*3); out=[]
for r in range(rows):
    for y in range(h): out.append(b'\0'+b''.join(tiles[r*cols+c][y] if r*cols+c<len(tiles) else black for c in range(cols)))
ch=lambda t,d: struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
open('sheet.png','wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>2I5B',cols*w,rows*h,8,2,0,0,0))+ch(b'IDAT',zlib.compress(b''.join(out),6))+ch(b'IEND',b'')); print(cols*w,rows*h,names)
PY
