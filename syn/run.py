#!/usr/bin/env python3
"""Compile CPU configurations for the Chameleon V2's FPGA and collect size and Fmax.

Usage: run.py [--seeds 1,2,3] [--mhz 125] [--jobs 4] [--mode "HIGH PERFORMANCE EFFORT"] name [name ...]
Reads cpu/gen/<name>.v (module <name>), works in syn/work/<name>_s<seed>, appends to
syn/results.tsv and keeps the reports in syn/reports/. No flash file is made: only
map, fit and timing analysis run, never the assembler."""
import argparse, concurrent.futures as cf, os, re, shutil, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
Q = os.environ.get("QUARTUS_BIN", r"C:\intelFPGA_lite\18.1\quartus\bin64")
ap = argparse.ArgumentParser()
ap.add_argument("--seeds", default="1"); ap.add_argument("--mhz", type=float, default=125)
ap.add_argument("--jobs", type=int, default=4); ap.add_argument("--tag", default="")
ap.add_argument("--mode", default="HIGH PERFORMANCE EFFORT"); ap.add_argument("names", nargs="+")
a = ap.parse_args()

def one(name, seed):
    run = f"{name}{a.tag}_s{seed}"
    d = os.path.join(ROOT, "syn", "work", run)
    shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    gen = os.path.join(ROOT, "cpu", "gen")
    subprocess.run([sys.executable, "-I", os.path.join(ROOT, "syn", "mkwrap.py"),
                    os.path.join(gen, name + ".v"), name, os.path.join(d, "wrap.v")], check=True)
    for f in os.listdir(gen):  # memory initialisation files
        if f.startswith(name + ".v_") and f.endswith(".bin"):
            shutil.copy(os.path.join(gen, f), d)
    open(os.path.join(d, "wrap.sdc"), "w").write(
        f"create_clock -name clk -period {1000 / a.mhz:.3f} [get_ports clk]\n"
        "derive_clock_uncertainty\nset_false_path -from [get_ports sin]\nset_false_path -to [get_ports sout]\n")
    open(os.path.join(d, "wrap.qsf"), "w").write("\n".join([
        'set_global_assignment -name FAMILY "Cyclone 10 LP"',
        "set_global_assignment -name DEVICE 10CL025YU256C8G",
        "set_global_assignment -name TOP_LEVEL_ENTITY wrap",
        "set_global_assignment -name PROJECT_OUTPUT_DIRECTORY out",
        f'set_global_assignment -name VERILOG_FILE "{os.path.join(gen, name + ".v").replace(chr(92), "/")}"',
        "set_global_assignment -name VERILOG_FILE wrap.v",
        "set_global_assignment -name SDC_FILE wrap.sdc",
        f"set_global_assignment -name SEED {seed}",
        f'set_global_assignment -name OPTIMIZATION_MODE "{a.mode}"',
        "set_global_assignment -name NUM_PARALLEL_PROCESSORS 2",
        "set_global_assignment -name AUTO_SHIFT_REGISTER_RECOGNITION OFF", ""]))
    open(os.path.join(d, "wrap.qpf"), "w").write('PROJECT_REVISION = "wrap"\n')
    open(os.path.join(d, "paths.tcl"), "w").write(
        "project_open wrap\ncreate_timing_netlist -model slow\nread_sdc\nupdate_timing_netlist\n"
        "report_timing -setup -npaths 40 -nworst 1 -detail summary -file out/paths.txt\n"
        "report_timing -setup -npaths 3 -nworst 1 -detail full_path -file out/worst.txt\nproject_close\n")
    t = time.time()
    for tool, args in (("quartus_map", ["wrap"]), ("quartus_fit", ["wrap"]), ("quartus_sta", ["wrap"]),
                       ("quartus_sta", ["-t", "paths.tcl"])):
        with open(os.path.join(d, "log.txt"), "a") as log:
            r = subprocess.run([os.path.join(Q, tool + ".exe")] + args, cwd=d, stdout=log, stderr=subprocess.STDOUT)
        if r.returncode:
            errs = [l for l in open(os.path.join(d, "log.txt"), errors="replace") if l.startswith("Error")][:4]
            return f"{run}\tFAILED in {tool}: " + " | ".join(e.strip()[:200] for e in errs)
    fit = open(os.path.join(d, "out", "wrap.fit.rpt"), errors="replace").read()
    sta = open(os.path.join(d, "out", "wrap.sta.rpt"), errors="replace").read()
    fmax = {}
    for temp in ("85C", "0C"):
        m = re.search(r"Slow 1200mV " + temp + r" Model Fmax Summary\s*;\n.*?\n;\s*([\d.]+) MHz\s*;", sta, re.S)
        fmax[temp] = m.group(1) if m else "?"
    # Row of the CPU instance: LEs, registers, memory bits, M9Ks, 9-bit multiplier elements
    hdr = re.search(r"; Compilation Hierarchy Node[^\n]*", fit).group(0).split(";")
    row = re.search(r"\n;\s+\|" + re.escape(name) + r":cpu\|[^\n]*", fit).group(0).split(";")
    col = {h.strip(): c.strip() for h, c in zip(hdr, row)}
    num = lambda k: re.sub(r"\s*\(.*", "", col.get(k, "?"))
    rep = os.path.join(ROOT, "syn", "reports"); os.makedirs(rep, exist_ok=True)
    for f in ("wrap.fit.summary", "paths.txt", "worst.txt"):
        shutil.copy(os.path.join(d, "out", f), os.path.join(rep, f"{run}.{f.replace('wrap.', '')}"))
    for f in ("db", "incremental_db"):
        shutil.rmtree(os.path.join(d, f), ignore_errors=True)
    line = "\t".join([run, fmax["85C"], fmax["0C"], num("Logic Cells"), num("Dedicated Logic Registers"), num("M9Ks"),
                      num("DSP Elements"), f"{a.mhz:.0f}", a.mode, f"{time.time() - t:.0f}"])
    with open(os.path.join(ROOT, "syn", "results.tsv"), "a") as f:
        f.write(line + "\n")
    return line

print("run\tFmax 85C\tFmax 0C\tLEs\tregisters\tM9K\t9-bit mult\tasked MHz\tmode\tseconds", flush=True)
with cf.ThreadPoolExecutor(a.jobs) as ex:
    for f in cf.as_completed([ex.submit(one, n, s) for n in a.names for s in a.seeds.split(",")]):
        print(f.result(), flush=True)
