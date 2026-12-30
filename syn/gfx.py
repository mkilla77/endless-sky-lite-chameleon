#!/usr/bin/env python3
"""Compile the graphics blocks (gfx/rtl) alone for the Chameleon V2's FPGA: size, block RAM and Fmax of each clock.

Usage: gfx.py [--seeds 1,2] [--jobs 4] [--clk 100] [--mclk 133] [--tag x] blitter|sdram_ctl|scanout|gfx_top ...
Every input comes from a register and every output goes into one, both in the port's own clock domain. Works in
syn/work/gfx_<name>_s<seed>, appends to syn/gfx_results.tsv. No flash file is made (map, fit and timing analysis only)."""
import argparse, concurrent.futures as cf, os, re, shutil, subprocess, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); Q = os.environ.get("QUARTUS_BIN", r"C:\intelFPGA_lite\18.1\quartus\bin64"); RTL = os.path.join(ROOT, "gfx", "rtl")
ap = argparse.ArgumentParser(); ap.add_argument("--seeds", default="1"); ap.add_argument("--jobs", type=int, default=4); ap.add_argument("--clk", type=float, default=100)
ap.add_argument("--mclk", type=float, default=133); ap.add_argument("--tag", default=""); ap.add_argument("names", nargs="+"); ap.add_argument("--param", action="append", default=[]); a = ap.parse_args()
# clock of each port; everything not named here belongs to the default clock of its module
CLOCKS = {"clk": a.clk, "mclk": a.mclk, "pclk": 40.0}
DOM = {"blitter": ("clk", {k: "mclk" for k in "mrst rv rw ra rl rt ack wd wm wpop dv dd dtag".split()}), "sdram_ctl": ("mclk", {}),
       "scanout": ("mclk", {k: "pclk" for k in "prst hs vs de rgb underrun".split()}),
       "gfx_top": ("mclk", {**{k: "clk" for k in "rst start cmds fb busy".split()}, **{k: "pclk" for k in "prst hs vs de rgb underrun".split()}})}

def ports(name):
    """name, direction and width of every port, from the module header (parameters replaced by their defaults)"""
    t = re.sub(r"//[^\n]*", "", open(os.path.join(RTL, name + ".sv"), encoding="utf-8").read()); h = re.search(r"module\s+" + name + r"\s*(#\s*\((.*?)\)\s*)?\((.*?)\);", t, re.S)
    par = {k: eval(v) for k, v in re.findall(r"(\w+)\s*=\s*(\d+)", h.group(2) or "")}; out = []; d = w = None
    for p in h.group(3).split(","):
        p = p.strip(); m = re.match(r"(input|output)?\s*(logic)?\s*(\[(.*?):0\])?\s*(\w+)$", p)
        if m.group(1): d = m.group(1); w = 1
        if m.group(2): w = 1
        if m.group(4): w = eval(m.group(4), {}, par) + 1
        out.append((m.group(5), d, w))
    return out

def wrap(name):
    dflt, dom = DOM[name]; p = ports(name); clocks = [x for x in p if x[0] in CLOCKS or (name == "sdram_ctl" and x[0] == "clk")]; L = []; conn = [f".{c[0]}({'mclk' if name == 'sdram_ctl' else c[0]})" for c in clocks]
    used = sorted({"mclk" if name == "sdram_ctl" else c[0] for c in clocks}); L.append("module wrap(" + ", ".join(f"input {c}" for c in used) + ", input sin, output reg sout);")
    outs = []
    for c in used:
        i = [x for x in p if x not in clocks and x[1] == "input" and dom.get(x[0], dflt) == c]; o = [x for x in p if x[1] == "output" and dom.get(x[0], dflt) == c]; ni, no = sum(x[2] for x in i), sum(x[2] for x in o)
        if ni:
            L.append(f"(* preserve *) reg [{ni}:0] i_{c}; always @(posedge {c}) i_{c} <= {{i_{c}[{ni - 1}:0], sin}};"); k = 0
            for x in i: conn.append(f".{x[0]}(i_{c}[{k + x[2] - 1}:{k}])"); k += x[2]
        if no:
            L.append(f"wire [{no - 1}:0] o_{c}; (* preserve *) reg [{no - 1}:0] q_{c}; reg [{no}:0] x_{c}; always @(posedge {c}) begin q_{c} <= o_{c}; x_{c} <= {{q_{c}, 1'b0}} ^ {{1'b0, x_{c}[{no - 1}:0]}} << 1; end"); outs.append(f"x_{c}[{no}]"); k = 0
            for x in o: conn.append(f".{x[0]}(o_{c}[{k + x[2] - 1}:{k}])"); k += x[2]
    L.append(f"always @(posedge {used[0]}) sout <= " + " ^ ".join(outs) + ";"); pr = f" #({', '.join('.' + k + '(' + v + ')' for k, v in (q.split('=') for q in a.param))})" if a.param else ""
    L.append(f"{name}{pr} dut (" + ", ".join(conn) + ");\nendmodule"); return "\n".join(L) + "\n", used

def one(name, seed):
    run = f"gfx_{name}{a.tag}_s{seed}"; d = os.path.join(ROOT, "syn", "work", run); shutil.rmtree(d, ignore_errors=True); os.makedirs(d); text, used = wrap(name); open(os.path.join(d, "wrap.v"), "w").write(text)
    open(os.path.join(d, "wrap.sdc"), "w").write("".join(f"create_clock -name {c} -period {1000 / CLOCKS[c]:.3f} [get_ports {c}]\n" for c in used) + ("set_clock_groups -asynchronous " + " ".join(f"-group {{{c}}}" for c in used) + "\n" if len(used) > 1 else "") + "derive_clock_uncertainty\nset_false_path -from [get_ports sin]\nset_false_path -to [get_ports sout]\n")
    open(os.path.join(d, "wrap.qsf"), "w").write("\n".join(['set_global_assignment -name FAMILY "Cyclone 10 LP"', "set_global_assignment -name DEVICE 10CL025YU256C8G", "set_global_assignment -name TOP_LEVEL_ENTITY wrap", "set_global_assignment -name PROJECT_OUTPUT_DIRECTORY out"]
        + [f'set_global_assignment -name SYSTEMVERILOG_FILE "{os.path.join(RTL, f).replace(chr(92), "/")}"' for f in sorted(os.listdir(RTL)) if f.endswith(".sv")]
        + ["set_global_assignment -name VERILOG_FILE wrap.v", "set_global_assignment -name SDC_FILE wrap.sdc", f"set_global_assignment -name SEED {seed}", 'set_global_assignment -name OPTIMIZATION_MODE "HIGH PERFORMANCE EFFORT"', "set_global_assignment -name NUM_PARALLEL_PROCESSORS 2", "set_global_assignment -name AUTO_SHIFT_REGISTER_RECOGNITION OFF", ""]))
    open(os.path.join(d, "wrap.qpf"), "w").write('PROJECT_REVISION = "wrap"\n')
    open(os.path.join(d, "paths.tcl"), "w").write("project_open wrap\ncreate_timing_netlist -model slow\nread_sdc\nupdate_timing_netlist\n" + "".join(f"report_timing -setup -npaths 60 -nworst 1 -to_clock {c} -detail summary -file out/paths_{c}.txt\nreport_timing -setup -npaths 6 -nworst 1 -to_clock {c} -detail full_path -file out/worst_{c}.txt\n" for c in used) + "project_close\n")
    t = time.time()
    for tool, args in (("quartus_map", ["wrap"]), ("quartus_fit", ["wrap"]), ("quartus_sta", ["wrap"]), ("quartus_sta", ["-t", "paths.tcl"])):
        with open(os.path.join(d, "log.txt"), "a") as log: r = subprocess.run([os.path.join(Q, tool + ".exe")] + args, cwd=d, stdout=log, stderr=subprocess.STDOUT)
        if r.returncode: return f"{run}\tFAILED in {tool}: " + " | ".join(l.strip()[:300] for l in [l for l in open(os.path.join(d, "log.txt"), errors="replace") if l.startswith("Error")][:6])
    fit = open(os.path.join(d, "out", "wrap.fit.rpt"), errors="replace").read(); sta = open(os.path.join(d, "out", "wrap.sta.rpt"), errors="replace").read(); fm = {}
    for temp in ("85C", "0C"):
        m = re.search(r"Slow 1200mV " + temp + r" Model Fmax Summary\s*;\n(.*?)\n\n", sta, re.S)
        for f, c in re.findall(r"\n;\s*([\d.]+) MHz\s*;[^;]*;\s*(\w+)", m.group(1)): fm.setdefault(c, []).append(f)
    hdr = re.search(r"; Compilation Hierarchy Node[^\n]*", fit).group(0).split(";"); num = lambda c, k: re.sub(r"\s*\(.*", "", c.get(k, "?"))
    row = lambda pat: [{h.strip(): x.strip() for h, x in zip(hdr, r.split(";"))} for r in re.findall(pat, fit)]; c = row(r"\n;\s+\|" + name + r":dut\|[^\n]*")[0]
    line = "\t".join([run, " ".join(f"{k} {'/'.join(v)}" for k, v in sorted(fm.items())), num(c, "Logic Cells"), num(c, "Dedicated Logic Registers"), num(c, "M9Ks"), num(c, "DSP Elements"), " ".join(f"{k}={v:.0f}" for k, v in CLOCKS.items() if k in used), " ".join(a.param) or "-", f"{time.time() - t:.0f}"])
    open(os.path.join(ROOT, "syn", "gfx_results.tsv"), "a").write(line + "\n")
    for f in ("db", "incremental_db"): shutil.rmtree(os.path.join(d, f), ignore_errors=True)
    return line

print("run\tFmax 85C/0C\tLEs\tregisters\tM9K\t9-bit mult\tasked\tparameters\tseconds", flush=True)
with cf.ThreadPoolExecutor(a.jobs) as ex:
    for f in cf.as_completed([ex.submit(one, n, s) for n in a.names for s in a.seeds.split(",")]): print(f.result(), flush=True)
