#!/usr/bin/env python3
"""stopread.py PORT: the PC stops the program while the copy unit reads the card; the boot program must find and read the card again (board.sh run PORT card=IMAGE)"""
from simlib import *; import random; b=es.Board(es.sim(int(sys.argv[1])),True); random.seed(3); bad=0
for k in range(5):
    b.start(); r=b.call(13,1,0); assert r[10],'no card'
    b.post(16,r[5],512,0x100000,0); time.sleep(random.uniform(0.05,0.6)); b.check(); b.write(0xFF4C,b'\0\0\0\0'); ch=b.ch # without STAY: the boot program has to read the card
    ch.begin(); ch.xfer(0x92,0,b'\0\0\0\x80'); ch.xfer(0x93,1,b'\0'); ch.xfer(0x9F); t=time.time(); b.n=None; a=None
    while time.time()-t<25:
        p=b.page()
        if p[1]==0x3154494B and p[2]: a='started from the card again'; break
        q=b.page(); time.sleep(.3); q2=b.page()
        if q[1]==q2[1]==0x544F4F42 and q2[3]!=q[3]: a='waits, card answer %d'%es.words(b.read(0xFF20,4))[0]; break
        time.sleep(.05)
    bad+=a!='started from the card again'; print(k,a,'%.0f ms'%(ch.state()[0]/1e3))
s=S.__new__(S); s.ch=b.ch; print(s.stat()); print('STOPREAD','FAILED' if bad else 'passed')
