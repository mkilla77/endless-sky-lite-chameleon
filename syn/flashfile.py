#!/usr/bin/env python3
"""Makes the flash file of a finished compile and checks it. Writes a file on the PC, nothing else.
  flashfile.py <run, e.g. chip_a1_s5> <name, e.g. eslite_a1> [--trial]     --trial: only in the run's folder, also for a run that is not good enough
Checks: every clock met at all corners; the SDRAM clock's counter; flash chip locked in the compiled netlist, clock chip connected (chip/sim/devtest.sh tests that it can only be read); the boot program in the
file is the present one; the file's beginning and size as in the cores that work on this board; the power estimate."""
import hashlib, json, os, re, shutil, subprocess, sys
J = os.path.join; HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); Q = os.environ.get("QUARTUS_BIN", r"C:\intelFPGA_lite\18.1\quartus\bin64"); sys.path.insert(0, J(ROOT, "board")); import flash
run, name = sys.argv[1:3]; trial = "--trial" in sys.argv; d = J(HERE, "work", run); bad = []
def check(ok, text): print(("ok      " if ok else "NOT OK  ") + text, flush=True); (None if ok else bad.append(text))
def tool(t, *args):
    r = subprocess.run([J(Q, t + ".exe"), *args], cwd=d, capture_output=True, text=True, errors="replace")
    if r.returncode: sys.exit(t + " failed:\n" + "\n".join(l for l in r.stdout.splitlines() if "Error" in l)[:2000])
    return r.stdout
rows = [l.rstrip("\n").split("\t") for l in open(J(HERE, "chip_results.tsv"), encoding="utf-8") if l.startswith(run + "\t")]; row = rows[-1]
sta = open(J(d, "out", "chip.sta.summary"), errors="replace").read(); slack = [float(x) for x in re.findall(r"^Slack : (-?[\d.]+)", sta, re.M)]; check(len(slack) > 20 and min(slack) >= 0, "timing: %d checks at all corners, smallest reserve %.3f ns" % (len(slack), min(slack)))
import pllcheck; k = pllcheck.moved(pllcheck.netlist(d)); check(k == 3 and "WRONG" not in "\t".join(row), "the step input moves clk%s of the PLL (3 = the SDRAM chip's clock), worked out from the netlist" % k)
m = open(J(d, "out", "chip.map.rpt"), errors="replace").read(); stuck = dict(re.findall(r'Pin "(\w+)" is stuck at (VCC|GND)', m)); check(stuck.get("flash_cs") == "VCC", "flash chip: its select line is stuck at %s (VCC = never selected)" % stuck.get("flash_cs")); fr = open(J(d, "out", "chip.fit.rpt"), errors="replace").read(); check("rtc_cs" not in stuck and re.search(r"(?m)^; rtc_cs +; N6 ", fr) is not None, "clock chip: its select line is driven by the chip, pin N6")
check(open(J(d, "rom.hex")).read() == open(J(ROOT, "chip", "rom", "rom.hex")).read(), "boot program: the present one")
build = int(re.search(r"BUILD = 32'h([0-9a-fA-F]+)", open(J(ROOT, "chip", "rtl", "chip.sv"), encoding="utf-8").read())[1], 16)
q = open(J(d, "chip.qsf")).read()
if "GENERATE_RBF_FILE" not in q: open(J(d, "chip.qsf"), "a").write("\nset_global_assignment -name GENERATE_RBF_FILE ON\n")
tool("quartus_asm", "chip"); rbf = J(d, "out", "chip.rbf"); data = open(rbf, "rb").read(); target = J(d, "out", name + ".rbf"); shutil.copyfile(rbf, target)
try: flash.rbf(target); good = True
except flash.No as e: good = False; print(e)
check(good, "file: %d bytes, name in the core list '%s'" % (len(data), flash.corename(target)))
ref = J(ROOT, "..", "chameleon-amiga", "build-clockport-rtc", "fpga", "chameleonv2_clockport", "MinimigAGA_Clockport_TC64V2.rbf")
if os.path.exists(ref): # the option bits at the beginning, before the configuration data itself
    r = open(ref, "rb").read(); same = next(i for i in range(4096) if r[i] != data[i]); print("        the first %d bytes equal the Amiga core's; then %s against its %s" % (same, data[same:same + 16].hex(), r[same:same + 16].hex())); check(same >= 38, "beginning as in the Amiga core's file")
tool("quartus_pow", "--read_settings_files=on", "--write_settings_files=off", "--use_vectorless_estimation=on", "--default_input_io_toggle_rate=12.5%", "chip")
p = dict(re.findall(r"^(.*?Power Dissipation) : ([\d.]+) mW", open(J(d, "out", "chip.pow.summary")).read(), re.M)); print("        power estimate: " + ", ".join("%s %s mW" % (k.replace(" Thermal Power Dissipation", ""), v) for k, v in p.items())); total = float(p["Total Thermal Power Dissipation"]); check(total < 1.25 * 446.04, "power %.0f %% of the Amiga core's (446 mW, the same estimate)" % (total / 4.4604))
if trial: print("trial only:", target); sys.exit(0)
if bad: sys.exit("NO FLASH FILE: %d checks failed" % len(bad))
o = J(ROOT, "board", "flash"); os.makedirs(o, exist_ok=True); f = J(o, name + ".rbf")
if os.path.exists(f) and open(f, "rb").read() != data: sys.exit("there is another file with this name: " + f)
shutil.copyfile(rbf, f); json.dump(dict(run=run, build="%08x" % build, sha256=hashlib.sha256(data).hexdigest(), bytes=len(data), smallest_reserve_ns=min(slack), power_mW=total, results=row), open(J(o, name + ".json"), "w"), indent=1); print("flash file:", f)
