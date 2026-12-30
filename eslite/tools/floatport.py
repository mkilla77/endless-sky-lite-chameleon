"""ES-lite float port (Stage 1b): writes a copy of the sources in which the game
logic computes in single precision, for an FPU without double (rv32imf).

Usage (from eslite/): python -I tools/floatport.py
Then: make VARIANT=rv32f FLOAT=1 ...   (the Makefile builds from gen/float/)

How: every "double" in src/, port/ and bench/ becomes "float", and the build adds
-fsingle-precision-constant so that literals such as .5 are floats too. Kept in
double, because they need more than 24 bits and run rarely:
  - parsing and writing data files (DataNode, DataWriter: values such as credits);
  - money (Account, Depreciation) and number formatting (Format);
  - the date to planet angle conversion (System::SetDate, patched below);
  - the play time counter (PlayerInfo).
A file is only rewritten when its content changes, so rebuilds stay incremental.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "gen", "float")
DIRS = ("src", "port", "bench", "game")

# Files left in double (header and implementation together).
KEEP = {
    "src/DataNode.h", "src/DataNode.cpp", "src/DataWriter.h", "src/DataWriter.cpp",
    "src/Account.h", "src/Account.cpp", "src/Depreciation.h", "src/Depreciation.cpp",
    "src/text/Format.h", "src/text/Format.cpp", "src/Mortgage.h", "src/Mortgage.cpp",
    "port/include/GL/glew.h", "port/include/AL/al.h", "port/include/port_float.h", "port/src/softfloat_fast.c",
}

# Exact replacements after the double -> float rewrite: (file, old, new).
PATCHES = [
    # Days since the epoch times degrees per day reach about 10^6 degrees: reduce
    # them in double before the conversion to a float angle.
    ("src/System.cpp",
     "	float now = date.DaysSinceEpoch();",
     "	double now = date.DaysSinceEpoch();"),
    ("src/System.cpp",
     "		object.angle = Angle(now * object.speed + object.offset);",
     "		object.angle = Angle(static_cast<float>(fmod(now * static_cast<double>(object.speed)\n"
     "			+ static_cast<double>(object.offset), 360.)));"),
    # Values from the data parser are doubles; without this, Angle(double) would be
    # ambiguous between Angle(float) and the explicit Angle(int32_t). A template, so
    # that it takes only doubles (Angle(0) stays Angle(float)).
    ("src/Angle.h",
     "	Angle(float degrees) noexcept;",
     "	Angle(float degrees) noexcept;\n"
     "	template<class T, typename std::enable_if<std::is_same<T, double>::value, int>::type = 0>\n"
     "	Angle(T degrees) noexcept : Angle(static_cast<float>(degrees)) {}"),
    # Attributes are 64-bit integers; "cond ? value : 0." would round them through a
    # float under -fsingle-precision-constant.
    ("src/Dictionary.cpp",
     "	return (pos.second ? this->data()[pos.first].second : 0.);",
     "	return (pos.second ? this->data()[pos.first].second : Type());"),
    ("src/Dictionary.cpp",
     "make_pair(StringInterner::Intern(key), 0.))->second;",
     "make_pair(StringInterner::Intern(key), Type()))->second;"),
    # Uniform and normal numbers in float, from the same 64-bit generator: the top
    # 24 bits of one output (instead of a 64-bit to float conversion), and the
    # polar method for the normal distribution.
    ("src/Random.cpp",
     "	return real(gen);",
     "	return static_cast<float>(static_cast<uint32_t>(gen() >> 40)) * (1.f / 16777216.f);"),
    ("src/Random.cpp",
     "	return sigma * normal(gen) + mean;",
     "	static bool saved = false;\n"
     "	static float next = 0.f;\n"
     "	if(saved)\n"
     "	{\n"
     "		saved = false;\n"
     "		return sigma * next + mean;\n"
     "	}\n"
     "	float x, y, r;\n"
     "	do {\n"
     "		x = 2.f * static_cast<float>(static_cast<uint32_t>(gen() >> 40)) * (1.f / 16777216.f) - 1.f;\n"
     "		y = 2.f * static_cast<float>(static_cast<uint32_t>(gen() >> 40)) * (1.f / 16777216.f) - 1.f;\n"
     "		r = x * x + y * y;\n"
     "	} while(r > 1.f || r == 0.f);\n"
     "	float scale = sqrt(-2.f * log(r) / r);\n"
     "	next = y * scale;\n"
     "	saved = true;\n"
     "	return sigma * x * scale + mean;"),
    # Play time adds 1/60 s per step; a float stops counting after about 3 days.
    ("src/PlayerInfo.h", "	float playTime = 0.;", "	double playTime = 0.;"),
]

WORD = re.compile(r"\bdouble\b")


def convert(rel, text):
    if rel in KEEP:
        return text
    text = WORD.sub("float", text)
    for path, old, new in PATCHES:
        if path == rel:
            if text.count(old) != 1:
                sys.exit(f"floatport: patch for {rel} does not match once: {old!r}")
            text = text.replace(old, new)
    return text


def main():
    written = kept = same = 0
    for top in DIRS:
        for base, _, files in os.walk(os.path.join(ROOT, top)):
            for name in files:
                if not name.endswith((".cpp", ".h", ".c", ".hpp")):
                    continue
                src = os.path.join(base, name)
                rel = os.path.relpath(src, ROOT).replace(os.sep, "/")
                with open(src, encoding="utf-8", errors="surrogateescape", newline="") as f:
                    text = f.read()
                out = convert(rel, text)
                kept += rel in KEEP
                dst = os.path.join(OUT, rel)
                if os.path.exists(dst):
                    with open(dst, encoding="utf-8", errors="surrogateescape", newline="") as f:
                        if f.read() == out:
                            same += 1
                            continue
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                with open(dst, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
                    f.write(out)
                written += 1
    # The kept files are compiled without -fsingle-precision-constant (see the Makefile).
    keep_cpp = " ".join(sorted(k for k in KEEP if k.endswith(".cpp")))
    mk = os.path.join(OUT, "keep.mk")
    text = f"# Written by tools/floatport.py: files of the float build that stay in double.\nFLOAT_KEEP := {keep_cpp}\n"
    if not os.path.exists(mk) or open(mk).read() != text:
        with open(mk, "w", newline="\n") as f:
            f.write(text)
    print(f"floatport: {written} files written, {same} unchanged, {kept} kept in double -> {OUT}")


if __name__ == "__main__":
    main()
