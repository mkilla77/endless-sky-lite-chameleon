#!/usr/bin/env python3
"""Which clock does the step input of the PLL really move? Worked out from the compiled netlist.   pllcheck.py <run folder>
Quartus puts three cells in front of PHASECOUNTERSELECT that translate the number in chip/board/clocks.v into the physical counter it chose, so the fit
report alone does not tell. (On 2026-12-23 a number taken from the fit report moved the CPU clock instead of the SDRAM chip's.)"""
import glob, os, re, subprocess, sys
Q = os.environ.get("QUARTUS_BIN", r"C:\intelFPGA_lite\18.1\quartus\bin64")
def netlist(d):
    r = subprocess.run([os.path.join(Q, "quartus_eda.exe"), "chip", "--simulation", "--functional=on", "--tool=modelsim_oem", "--format=verilog", "--output_directory=" + os.path.join(d, "vo").replace("\\", "/")], cwd=d, capture_output=True, text=True, errors="replace")
    f = os.path.join(d, "vo", "chip.vo")
    if r.returncode or not os.path.exists(f): raise RuntimeError("quartus_eda failed in " + d)
    return open(f, errors="replace").read()
def moved(s): # -> index of the PLL output (0-4) that the step input moves, or None
    lut = {m[1]: int(m[2], 16) for m in re.finditer(r"defparam \\(\S+) \.lut_mask = 16'h(\w+);", s)}; cells = {}
    for m in re.finditer(r"cyclone10lp_lcell_comb \\(\S*(?:altpll_dyn_phase|remap_decoy)\S*) \((.*?)\);", s, re.S): cells[m[1]] = {k: v.strip() for k, v in re.findall(r"\.(data[abcd]|combout)\((.*?)\)\s*[,)]?", re.sub(r"//.*", "", m[2]))}
    drives = {c["combout"].strip("\\ "): n for n, c in cells.items()}
    def value(net):
        net = net.strip(); inv = net.startswith("!"); net = net.lstrip("!").strip("\\ ")
        if net in ("gnd", "vcc"): return (net == "vcc") ^ inv
        n = drives[net]; c = cells[n]; return bool(lut[n] >> sum(value(c[p]) << i for i, p in enumerate(("dataa", "datab", "datac", "datad"))) & 1) ^ inv
    sel = re.search(r"\.phasecounterselect\(\{(.*?)\}\)", s)[1].split(","); code = sum(value(x) << (2 - i) for i, x in enumerate(sel)); of = {int(c[1:]): int(k) for k, c in re.findall(r"pll1 \.clk(\d)_counter = \"(c\d)\"", s)}
    return of.get(code - 2)
if __name__ == "__main__": k = moved(netlist(sys.argv[1])); print("the step input moves clk%s (%s)" % (k, {0: "CPU", 1: "memory unit", 2: "pixels", 3: "SDRAM chip: right"}.get(k, "?"))); sys.exit(k != 3)
