# // AI-assisted: 逐表比对指定 SDK 提交与导入数组，待人工校验
from pathlib import Path
import os
import re
import subprocess

sdk = Path(os.environ.get("SDK_DIR", Path.home() / "armino/bk_avdk_smp"))
source = "ap/components/bk_peripheral/src/dvp/dvp_gc2145.c"
commit = "398cab28b938e69ba2071a597daf00845dd080b6"
original = subprocess.check_output(["git", "-C", sdk, "show", commit + ":" + source])
assert original == (sdk / source).read_bytes()
driver = (Path(__file__).resolve().parents[2] / "src/nuttx/drivers/video/gc2145.c").read_bytes()
tables = re.findall(rb"const uint8_t sensor_gc2145_.*?\n};", original, re.S)[:6]
assert len(tables) == 6
for table in tables:
    assert driver.count(b"static " + table) == 1
    live = re.sub(rb"#if 0.*?#endif|//[^\n]*", b"", table, flags=re.S)
    pairs = re.findall(rb"\{\s*0x[\da-f]+,\s*0x[\da-f]+\s*\}", live, re.I)
    print("PASS", table.split(b"[")[0].split()[-1].decode(), len(pairs), "pairs")
