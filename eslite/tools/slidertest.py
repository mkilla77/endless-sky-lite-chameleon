"""Work container: do the sound sliders work?   J=6 python3 slidertest.py   (about 3 minutes)
The same flight with a fight in the emulator, each time with one slider of the Audio page pulled to zero, recorded (--wav) and compared in tenths of a second."""
import re,os,subprocess,struct,sys,array,math
from concurrent.futures import ThreadPoolExecutor
W="/work/eslite"; X="/b/snd"; E=os.environ.get("ELF","/b/eslite/build/rv32fc-h7/game.elf"); os.makedirs(X,exist_ok=True)
t=open("/work/upstream/endless-sky/data/_ui/interfaces.txt").read(); t=t[t.index('interface "audio"'):]; t=t[:t.index("\ninterface",20)]
box={m[1]:(float(m[2]),float(m[3]),float(m[4]),float(m[5])) for m in re.finditer(r'box "([^"]*volume) box"\s+center (\S+) (\S+)\s+dimensions (\S+) (\S+)',t)}; print(box)
AL="data/_deprecated,"+",".join("data/"+a for a in "avgi bunrodea coalition drak gegno hai iije incipias kahet korath pug quarg remnant rulei sheragi successors vyrmeid wanderer".split())
O=["-r","/tmp/es","--index",W+"/build/eslite-index.txt","--exclude",AL,"--sprites",W+"/assets/sprites.tsv","--raw","/b/raw","--half-art","--masks",W+"/assets/masks.tsv","--art","/b/art"]
R=open(W+"/game/scripts/round.txt").read(); R="\n".join(l for l in R.split("\n") if not l.startswith("#"))
def play(n):
    x,y=(400,300)
    if n!="base": cx,cy,w,h=box[n]; x,y=(cx-w/2+11,cy) if w>h else (cx,cy+h/2-11)
    d=X+"/"+n.replace(" ","_"); os.makedirs(d+"/ESLITE",exist_ok=True)
    open(d+"/s.txt","w").write("wait 60\nnohelp\nkey p\nwait 6\nkey a\nwait 10\nclick %g %g\nwait 10\nshot 00-%s\nkey Escape\nwait 20\n"%(x,y,n.split()[0])+R.replace("quit","wait 60\nquit"))
    r=lambda *a: subprocess.run(["nice"]+list(a),capture_output=True,text=True)
    subprocess.run(["nice","qemu-riscv32",E]+O+["--script",d+"/s.txt","--snapshot",d+"/a.snap"],cwd="/b/eslite",capture_output=True)
    q=r("python3",W+"/tools/mkgame.py",d+"/a.snap",E,d+"/card","--art","/b/art/ART.PAK","--saves","--title","snd"); r("python3","/work/soft/test/mkfat.py",d+"/c.img",d+"/card","--mb","400","--per","8")
    open(d+"/end.txt","w").write("log END of the script\n+300 end\n")
    p=r("/b/emu5",d+"/c.img",d+"/card/ESLITE.BIN","--core","26122901","--seconds","200","--timed","1.09","--events",d+"/end.txt","--shots",d,"--log",d+"/log","--wav",d+"/a.wav")
    os.remove(d+"/a.snap"); os.remove(d+"/c.img"); subprocess.run(["rm","-r",d+"/card"]) if d.startswith("/b/snd/") else 0
    l=[s for s in open(d+"/log").read().split("\n") if "END of" in s or "FAILED" in s]; return n,l,p.returncode
if __name__=="__main__":
    names=["base"]+sorted(box)
    with ThreadPoolExecutor(int(os.environ.get("J","5"))) as ex: res=list(ex.map(play,names))
    w=lambda n: array.array('h',open(X+'/'+n+'/a.wav','rb').read()[44:])
    def e(s): return [math.sqrt(sum(float(v)*v for v in s[i:i+9600:2])/4800) for i in range(0,len(s)-9600,9600)]
    b=e(w("base"))
    for f in sorted(glob.glob("/b/snd/*_volume")):
        n=f.split("/")[-1]; s=e(w(n)); k=min(len(s),len(b)); q=[i for i in range(k) if b[i]>40 and s[i]<.7*b[i]]; print("%-20s tenths of a second clearly quieter: %4d (silent now: %d), louder: %d; first at %s s"%(n,len(q),sum(s[i]<5 for i in q),sum(s[i]>1.4*b[i]+20 for i in range(k)),[i/10 for i in q[:8]]))
