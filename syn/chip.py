#!/usr/bin/env python3
"""Compile the whole chip (chip/board + chip/rtl + gfx/rtl + the CPU) for the Chameleon V2 with its real pins: size, block RAM and
slack of every clock, SDRAM pins included. Map, fit and timing analysis only: no flash file is made.

Usage: chip.py [--seeds 1,2,3] [--jobs 3] [--tag x] [--cpu VxP] [--cpumhz 100] [--phase -2656] [--tight 0.6] [--cl 2] [--set NAME=VALUE ...]
--cl: the SDRAM's CAS latency (default: what chip.sv says).
--tight: the fitter alone (not the timing analysis) has to meet the CPU clock with this many ns to spare.
Works in syn/work/chip<tag>_s<seed>, appends to syn/chip_results.tsv."""
import argparse, concurrent.futures as cf, os, re, shutil, subprocess, time, pllcheck
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); Q = os.environ.get("QUARTUS_BIN", r"C:\intelFPGA_lite\18.1\quartus\bin64"); J = os.path.join
ap = argparse.ArgumentParser(); ap.add_argument("--seeds", default="1"); ap.add_argument("--jobs", type=int, default=3); ap.add_argument("--tag", default=""); ap.add_argument("--cpu", default="VxP"); ap.add_argument("--cpumhz", type=float, default=100)
ap.add_argument("--phase", default="-2656"); ap.add_argument("--tight", type=float, default=0); ap.add_argument("--cl", type=int, default=0); ap.add_argument("--keep", action="store_true"); ap.add_argument("--maponly", action="store_true"); ap.add_argument("--set", action="append", default=[]); a = ap.parse_args()
# CPU clock -> PLL: multiplier and divider (from 50 MHz) for CPU, SDRAM (133.3 MHz; 125.7 next to 110) and pixels
PLL = {100: (2, 1, 8, 3, 4, 5), 88.9: (16, 9, 8, 3, 4, 5), 80: (8, 5, 8, 3, 4, 5), 110: (11, 5, 88, 35, 4, 5)}[a.cpumhz]
MODE = ['OPTIMIZATION_MODE=HIGH PERFORMANCE EFFORT']

def one(seed):
    run = f"chip{a.tag}_s{seed}"; d = J(ROOT, "syn", "work", run); shutil.rmtree(d, ignore_errors=True); os.makedirs(d); fs = lambda *p: J(ROOT, *p).replace("\\", "/")
    shutil.copy(J(ROOT, "chip", "rom", "rom.hex"), d); src = []
    c = open(J(ROOT, "chip", "board", "clocks.v")).read()
    c = re.sub(r"MCPU = 2.*?-3750\"", "MCPU = %d, DCPU = %d, MMEM = %d, DMEM = %d, MPIX = %d, DPIX = %d, RAMPHASE = \"%s\"" % (*PLL, a.phase), c); open(J(d, "clocks.v"), "w").write(c)
    for sub in ("chip/rtl", "gfx/rtl"): src += [f'SYSTEMVERILOG_FILE "{fs(sub, f)}"' for f in sorted(os.listdir(J(ROOT, sub))) if f.endswith(".sv")]
    if a.cl:
        cv, n = re.subn(r"\bCL = \d", f"CL = {a.cl}", open(J(ROOT, "chip", "rtl", "chip.sv"), encoding="utf-8").read()); assert n == 1; open(J(d, "chip.sv"), "w", encoding="utf-8").write(cv)
        src = ["SYSTEMVERILOG_FILE chip.sv" if "/chip/rtl/chip.sv" in x else x for x in src]
    v = open(J(ROOT, "cpu", "gen", a.cpu + ".v")).read(); open(J(d, "cpu.v"), "w").write(v if a.cpu == "VxP" else re.sub(r"\bmodule " + a.cpu + r"\b", "module VxP", v))
    src += ["VERILOG_FILE cpu.v", "VERILOG_FILE clocks.v"] + [f'VHDL_FILE "{fs("chip", "board", f)}"' for f in sorted(os.listdir(J(ROOT, "chip", "board"))) if f.endswith(".vhd")]
    io = "".join(f"set_instance_assignment -name FAST_OUTPUT_REGISTER ON -to {p}\n" for p in ["ram_a[*]", "ram_ba[*]", "ram_cas", "ram_ras", "ram_we", "ram_ldqm", "ram_udqm", "ram_d[*]", "red[*]", "grn[*]", "blu[*]", "hsync_n", "vsync_n", "spi_clk", "spi_mosi"]) \
        + "set_instance_assignment -name FAST_INPUT_REGISTER ON -to ram_d[*]\nset_instance_assignment -name FAST_INPUT_REGISTER ON -to spi_miso\nset_instance_assignment -name FAST_OUTPUT_ENABLE_REGISTER ON -to ram_d[*]\n" + "".join(f"set_instance_assignment -name CURRENT_STRENGTH_NEW 4MA -to {p}\n" for p in ("ser_out_clk", "ser_out_dat", "ser_out_rclk"))
    glob = ['FAMILY "Cyclone 10 LP"', "DEVICE 10CL025YU256C8G", "TOP_LEVEL_ENTITY chameleon2_toplevel", "PROJECT_OUTPUT_DIRECTORY out", "VHDL_INPUT_VERSION VHDL_2008", 'STRATIX_DEVICE_IO_STANDARD "3.3-V LVTTL"', "NOMINAL_CORE_SUPPLY_VOLTAGE 1.2V", 'CYCLONEIII_CONFIGURATION_SCHEME "PASSIVE SERIAL"', "USE_CONFIGURATION_DEVICE OFF", "CRC_ERROR_OPEN_DRAIN OFF",
        'CYCLONEII_RESERVE_NCEO_AFTER_CONFIGURATION "USE AS REGULAR IO"', 'RESERVE_DATA0_AFTER_CONFIGURATION "USE AS REGULAR IO"', 'RESERVE_DATA1_AFTER_CONFIGURATION "USE AS REGULAR IO"', 'RESERVE_FLASH_NCE_AFTER_CONFIGURATION "USE AS REGULAR IO"', 'RESERVE_DCLK_AFTER_CONFIGURATION "USE AS PROGRAMMING PIN"',
        "MIN_CORE_JUNCTION_TEMP 0", "MAX_CORE_JUNCTION_TEMP 85", "TIMING_ANALYZER_MULTICORNER_ANALYSIS ON", f"SEED {seed}", "NUM_PARALLEL_PROCESSORS 2", "AUTO_SHIFT_REGISTER_RECOGNITION OFF", f'SDC_FILE "{fs("chip", "board", "chip.sdc")}"', "SDC_FILE tight.sdc"] + src + ['%s "%s"' % tuple(x.split("=", 1)) for x in MODE + a.set]
    open(J(d, "chip.qsf"), "w").write("".join(f"set_global_assignment -name {g}\n" for g in glob) + open(J(ROOT, "chip", "board", "pins.qsf")).read() + io); open(J(d, "chip.qpf"), "w").write('PROJECT_REVISION = "chip"\n')
    open(J(d, "tight.sdc"), "w").write('if {$::quartus(nameofexecutable) == "quartus_fit"} {\n\tset c [get_clocks "pll|p|auto_generated|pll1|clk\\[0\\]"]\n\tset_clock_uncertainty -add -setup -from $c -to $c %.2f\n}\n' % a.tight if a.tight else "")
    K = {"cpu": "0", "mem": "1", "pix": "2"}; ck = lambda i: '[get_clocks "pll|p|auto_generated|pll1|clk\\[' + i + '\\]"]'
    open(J(d, "paths.tcl"), "w").write("project_open chip\ncreate_timing_netlist -model slow\nread_sdc\nupdate_timing_netlist\n" + "".join(f"report_timing -setup -npaths 300 -nworst 1 -to_clock {ck(i)} -from_clock {ck(i)} -detail summary -file out/paths_{k}.txt\nreport_timing -setup -npaths 8 -nworst 1 -to_clock {ck(i)} -from_clock {ck(i)} -detail full_path -file out/worst_{k}.txt\n" for k, i in K.items())
        + "report_timing -setup -npaths 60 -nworst 1 -to_clock ram -detail summary -file out/paths_ramout.txt\nreport_timing -hold -npaths 20 -nworst 1 -to_clock ram -detail summary -file out/hold_ramout.txt\n" + "".join(f"report_timing -{s} -npaths 20 -nworst 1 -from_clock ram -to_clock {ck('1')} -detail {x} -file out/{s}_ramin_{x}.txt\n" for s in ("setup", "hold") for x in ("summary", "full_path")) + "project_close\n")
    t = time.time()
    for tool, args in (("quartus_map", ["chip"]), ("quartus_fit", ["chip"]), ("quartus_sta", ["chip"]), ("quartus_sta", ["-t", "paths.tcl"])):
        if a.maponly and tool != "quartus_map": break
        with open(J(d, "log.txt"), "a") as log: r = subprocess.run([J(Q, tool + ".exe")] + args, cwd=d, stdout=log, stderr=subprocess.STDOUT)
        if r.returncode: return f"{run}\tFAILED in {tool}: " + " | ".join(l.strip()[:300] for l in [l for l in open(J(d, "log.txt"), errors="replace") if l.startswith("Error")][:6])
    if a.maponly: return run + "\t" + " ".join(re.sub(r"\s+", " ", l.strip(" ;\n")) for l in open(J(d, "out", "chip.map.summary")) if "Total" in l)
    fit = open(J(d, "out", "chip.fit.summary"), errors="replace").read(); sta = open(J(d, "out", "chip.sta.rpt"), errors="replace").read(); num = lambda k: re.search(k + r"\s*:\s*([\d,]+)", fit).group(1).replace(",", ""); names = {"clk[0]": "cpu", "clk[1]": "mem", "clk[2]": "pix", "ram": "ram"}; out = []
    # the movable SDRAM clock (chip/rtl/ramphase.sv): which output does the step input move? From the netlist, not from the fit report
    k = pllcheck.moved(pllcheck.netlist(d)); wrong = "" if k == 3 else f"WRONG CLOCK MOVED clk{k} "
    short = lambda s: names.get(s.split("|")[-1].strip().strip('"'), None)
    def table(title):
        r = {}
        for temp in ("85C", "0C"):
            m = re.search(r"; Slow 1200mV " + temp + " Model " + title + r"\s*;\n(.*?)\n\n", sta, re.S)
            for l in (m.group(1).split("\n") if m else []):
                p = [x.strip() for x in l.strip("; ").split(";")]
                if title == "Fmax Summary" and len(p) >= 3 and "MHz" in p[0] and short(p[2]): r.setdefault(short(p[2]), []).append(p[0].replace(" MHz", ""))
                if title != "Fmax Summary" and len(p) >= 2 and re.match(r"-?[\d.]+$", p[1]) and short(p[0]): r.setdefault(short(p[0]), []).append(p[1])
        return " ".join(f"{k} {'/'.join(v)}" for k, v in sorted(r.items()))
    m9 = re.search(r"; M9Ks\s*;\s*(\d+)", open(J(d, "out", "chip.fit.rpt"), errors="replace").read()).group(1)
    line = "\t".join([run, table("Fmax Summary"), table("Setup Summary"), table("Hold Summary"), num("Total logic elements"), num("Total registers"), m9, num("Embedded Multiplier 9-bit elements"), f"{a.cpumhz:g}", a.phase, wrong + " ".join(a.set + ([f"tight={a.tight:g}"] if a.tight else []) + ([f"CL={a.cl}"] if a.cl else [])) or "-", f"{time.time() - t:.0f}"])
    open(J(ROOT, "syn", "chip_results.tsv"), "a").write(line + "\n")
    if not a.keep:
        for f in ("db", "incremental_db"): shutil.rmtree(J(d, f), ignore_errors=True)
    return line

H = "run\tFmax 85C/0C\tsetup slack\thold slack\tLEs\tregisters\tM9K\t9-bit mult\tCPU MHz\tram phase\toptions\tseconds"
if not os.path.exists(J(ROOT, "syn", "chip_results.tsv")): open(J(ROOT, "syn", "chip_results.tsv"), "w").write(H + "\n")
print(H, flush=True)
with cf.ThreadPoolExecutor(a.jobs) as ex:
    for f in cf.as_completed([ex.submit(one, s) for s in a.seeds.split(",")]): print(f.result(), flush=True)
