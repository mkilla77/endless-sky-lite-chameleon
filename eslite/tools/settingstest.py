"""Work container: which settings of the settings pages do something?   python3 settingstest.py [s0-20 ...]   (J=11: plays at a time; all 63 in about 3 minutes)
Switches one setting on the real settings page (sPAGE-LINE), then the same play through all screens (settingstest-play.txt) on the checked PC version, and compares the
game's state after every step ("logic") and 70 pictures with a play without the change. 0 pictures: no effect, or the play has no occasion for it. Results: /b/set."""
import subprocess, hashlib, os, sys, glob, shutil
from concurrent.futures import ThreadPoolExecutor
W="/work/eslite"; N=os.environ.get("NAT","/b/natC"); X="/b/set"; os.makedirs(X,exist_ok=True)
AL="data/_deprecated,"+",".join("data/"+a for a in "avgi bunrodea coalition drak gegno hai iije incipias kahet korath pug quarg remnant rulei sheragi successors vyrmeid wanderer".split())
O=["-r","/tmp/es","--index",W+"/build/eslite-index.txt","--exclude",AL,"--sprites",W+"/assets/sprites.tsv","--raw","/b/raw","--half-art","--masks",W+"/assets/masks.tsv","--art","/b/art"]
PLAY=open(W+"/tools/settingstest-play.txt").read()
def script(page,idx,press):
    s="wait 60\nnohelp\nkey p\nwait 6\nkey s\nwait 6\n"+"key n\nwait 6\n"*page+"key F9\nwait 6\n"*(2-page)+"key Down\nwait 2\n"*idx+"key F9\nwait 2\n"*(32-idx)+"shot 00-before\n"+(("key %s\n"%press)+"wait 6\n")+"shot 00-after\nkey Escape\nwait 20\n"
    return s+PLAY
def play(job):
    name,page,idx,press=job; d=X+"/"+name; shutil.rmtree(d,ignore_errors=True); os.makedirs(d); open(d+"/s.txt","w").write(script(page,idx,press))
    env=dict(os.environ,SMOOTH="1"); r=3; out=b""
    while r==3:
        p=subprocess.run(["timeout","240","nice","build/native/game.elf"]+O+["--script",d+"/s.txt","--shots",d,"--resume",d+"/keep","--seed","5","--hash"],cwd=N,env=env,capture_output=True); r=p.returncode; out+=p.stdout
    H=[l for l in out.split(b"\n") if l.startswith(b"H ")]; bad=[l.decode() for l in out.split(b"\n") if b"SCRIPT FAILED" in l]; st=[l.decode()[:200] for l in out.split(b"\n") if l.startswith(b"STATE")]
    shots={}
    for f in sorted(glob.glob(d+"/*.bmp")):
        b=open(f,"rb").read(); n=os.path.basename(f)[:-4]; shots[n]=hashlib.md5(b).hexdigest()
        if not (n.startswith("00") or n in ("13-thrust","24-fight","19-jump14","19-jump18") or name in ("base","base2") or n in os.environ.get("KEEP","").split()): os.remove(f)
    hs=[l.split()[2].decode() for l in H]; return name,dict(exit=r,H=hs,shots=shots,bad=bad,state=st)
if __name__=="__main__":
    import json
    jobs=[("base",0,0,"F9"),("base2",1,3,"F9")]; 
    if len(sys.argv)<2: jobs+=[("s%d-%02d"%(p,i),p,i,"Return") for p,n in ((0,26),(1,31),(2,8)) for i in range(n)]
    else: jobs+=[(a,int(a[1]),int(a[3:]),"Return") for a in sys.argv[1:]]
    with ThreadPoolExecutor(int(os.environ.get("J","8"))) as ex: R=dict(ex.map(play,jobs))
    json.dump(R,open(X+"/result.json","w")); b=R["base"]; print("base: exit",b["exit"],len(b["H"]),"steps",len(b["shots"]),"shots",b["bad"][:3]); 
    for k,v in R.items():
        diff=[n for n in b["shots"] if not n.startswith("00") and v["shots"].get(n)!=b["shots"][n]]; first=next((i for i,(x,y) in enumerate(zip(b["H"],v["H"])) if x!=y),None if len(b["H"])==len(v["H"]) else -1)
        print("%-7s exit %d toggled %-5s logic %-14s pictures different: %d of %d: %s %s"%(k,v["exit"],v["shots"].get("00-before")!=v["shots"].get("00-after"),"same" if first is None else "from step %d"%first,len(diff),len(b["shots"])-2," ".join(diff)[:150],v["bad"][:1]))
