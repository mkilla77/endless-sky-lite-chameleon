import sys,time,struct,zlib; sys.dont_write_bytecode=True; sys.path.insert(0,__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'..','..','board')); import es
SP='.'
class S:
    def __init__(s,port): s.ch=es.sim(port)
    def ms(s): return s.ch.state()[0]/1e3
    def run(s,ms,lim=100):
        t=s.ms()+ms; w=time.time()
        while s.ms()<t and time.time()-w<lim: time.sleep(.2)
    def x(s,op,data=b'',n=0): s.ch.send(bytes([op,n])+data); return s.ch.get(34)
    def key(s,*c): s.x(0xE5,bytes(c),len(c))
    def tap(s,c): s.key(c,0xF0,c)
    def mouse(s,dx,dy,b=0): s.x(0xE6,struct.pack('<bbB',dx,dy,b))
    def lines(s,joy=0,keys=0): s.x(0xE4,struct.pack('<IQ',~joy&0xFFFFFFF,~keys&(1<<64)-1))
    def buttons(s,v): s.x(0xE3,bytes([255-v]))
    def stat(s): return dict(zip('cardfaults blocks commands minT ps2faults mousebytes mouseon kbdbytes'.split(),struct.unpack_from('<8I',s.x(0xE7),2)))
    def life(s): return es.words(s.ch.peek(0xFF0C,4))[0]
    def idle(s,lim=100): # the menu's loop runs again
        w=time.time(); a=s.life()
        while time.time()-w<lim:
            time.sleep(.5); b=s.life()
            if b>a+1: return True
        return False
    def shot(s,name,at=0x1D90000):
        d=s.ch.peek(at,960000); rows=[]
        for y in range(600):
            v=struct.unpack_from('<800H',d,y*1600); rows.append(b'\0'+b''.join(bytes(((p>>10&31)*255//31,(p>>5&31)*255//31,(p&31)*255//31)) for p in v))
        c=lambda t,b: struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
        open(SP+'\\'+name,'wb').write(b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',800,600,8,2,0,0,0))+c(b'IDAT',zlib.compress(b''.join(rows),6))+c(b'IEND',b''))
