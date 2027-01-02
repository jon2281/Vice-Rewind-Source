"""Build ViceReport and its matching radio header locally on 64-bit Windows."""
import hashlib
import os
from pathlib import Path
import subprocess

source = Path(__file__).resolve().parent
out = source / "out"
out.mkdir()  # Avoid overwriting earlier work.
compiler = Path(os.environ["SystemRoot"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
refs = ["System.Core", "System.Windows.Forms", "System.Drawing", "System.IO.Compression", "System.IO.Compression.FileSystem"]
for test in (False, True):
    inputs = ["ReportData.cs", "Publish.cs", "ReportUI.cs"] + (["ReportTests.cs"] if test else [])
    binary = out / ("ReportTests.exe" if test else "ViceReport.exe")
    args = [str(compiler), "/nologo", "/platform:x64", "/optimize+", "/codepage:65001",
            "/target:" + ("exe" if test else "winexe"), "/main:ViceReports." + ("Tests" if test else "Program"),
            "/out:" + str(binary)] + ["/r:" + ref + ".dll" for ref in refs] + inputs
    subprocess.run(args, cwd=source, check=True)
subprocess.run([str(out / "ReportTests.exe"), str(out)], cwd=out, check=True)
exe = (out / "ViceReport.exe").read_bytes()
digest = hashlib.sha256(exe).digest()
header = ("#pragma once\n#include <array>\nnamespace va_support {\n"
          "inline constexpr long long expectedSize=" + str(len(exe)) + ";\n"
          "inline constexpr std::array<unsigned char,32> expectedDigest{" +
          ",".join("0x%02x" % v for v in digest) + "};\n}\n")
(out / "support_hash.hpp").write_bytes(header.encode("ascii"))
print("ViceReport.exe SHA-256", digest.hex())
print("For Vice Air, copy out/support_hash.hpp to the radio src directory before building the plug-in.")
