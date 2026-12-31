"""把 Mac 版的 JSON 資料轉成 data/ 的純文字檔（輸入法不必帶 JSON 解析器）。
用法：python3 tools/convert_data.py <miao-mi>/MiaoMiIM/Resources
同音字先依字頻排好，執行時不需要字頻表。"""
import json, pathlib, sys

src, dst = pathlib.Path(sys.argv[1]), pathlib.Path(__file__).parent.parent / "data"
load = lambda n: json.loads((src / f"{n}.json").read_text("utf-8"))
freq, zy = load("char_freq"), load("zhuyin_data")
z = [f"z\t{k}\t{' '.join(sorted(v, key=lambda c: -freq.get(c, 0)))}" for k, v in zy["zhuyin_to_chars"].items()]
c = [f"c\t{k}\t{' '.join(v)}" for k, v in zy["char_to_zhuyins"].items()]
m = [f"{tag}\t{k}\t{v}" for tag in ("t2s", "s2t") for k, v in load(tag).items()]
(dst / "zhuyin.txt").write_text("\n".join(z + c) + "\n", "utf-8", newline="\n")
(dst / "convert.txt").write_text("\n".join(m) + "\n", "utf-8", newline="\n")
print(len(z), len(c), len(m))
