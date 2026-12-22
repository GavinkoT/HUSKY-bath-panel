#!/usr/bin/env python3
"""檢查專案設定 (不需要 ESPHome): 讀入主檔與 packages/, 依 ESPHome 規則合併, 驗證
  YAML 語法、id() 引用都有定義、頁面 / 腳本 / 圖片 / 字型 / 圖檔是否存在、中文字是否都在字型字元清單裡、
  每個套件只引用到存在的 id (跨套件相依一覽)。"""
import re, sys, yaml, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
class L(yaml.SafeLoader): pass
for t in ("!secret", "!lambda", "!extend", "!remove"):
    L.add_constructor(t, lambda l, n: l.construct_scalar(n))
def _inc(loader, node):
    p = (root / loader.construct_scalar(node)).resolve()
    return yaml.load(p.read_text(encoding="utf-8"), Loader=L)
L.add_constructor("!include", _inc)

main_txt = (root / "husky-bath-panel.yaml").read_text(encoding="utf-8")
main = yaml.load(main_txt, Loader=L)
errors = []

def merge(a, b):
    """近似 ESPHome 的 merge_config: dict 遞迴合併; list 依 id 合併、其餘串接。"""
    if isinstance(a, dict) and isinstance(b, dict):
        out = dict(a)
        for k, v in b.items():
            out[k] = merge(out[k], v) if k in out else v
        return out
    if isinstance(a, list) and isinstance(b, list):
        out = list(a)
        for item in b:
            if isinstance(item, dict) and "id" in item:
                for i, e in enumerate(out):
                    if isinstance(e, dict) and e.get("id") == item["id"]:
                        out[i] = merge(e, item); break
                else: out.append(item)
            else: out.append(item)
        return out
    return b

pkg_files = sorted((root / "packages").glob("*.yaml"))
packages = {f.name: yaml.load(f.read_text(encoding="utf-8"), Loader=L) for f in pkg_files}
included = [v for v in main.get("packages", {}).values()]
if len(included) != len(pkg_files): errors.append(f"主檔引用 {len(included)} 個套件, packages/ 有 {len(pkg_files)} 個")
cfg = {}
for pk in included: cfg = merge(cfg, pk)
cfg = merge(cfg, {k: v for k, v in main.items() if k != "packages"})

def _code(f):   # 註解行 (含被註解掉的範例) 不參與檢查
    return "\n".join(l for l in f.read_text(encoding="utf-8").splitlines() if not l.lstrip().startswith("#"))
txt = "\n".join(_code(f) for f in pkg_files)
defined = set(re.findall(r"^\s*(?:- )?id: (\w+)", txt, re.M))
used = set(re.findall(r"\bid\((\w+)\)", txt))
for m in sorted(used - defined): errors.append(f"id({m}) 沒有定義")
# 重複的頂層 id (不同套件各定義一次同一個 id 會被 ESPHome 合併 -> 視為錯誤, 除非是 lvgl 頁面 / 腳本等合併情況)
ids_by_file = {}
for f in pkg_files:
    for m in re.findall(r"^  - id: (\w+)", f.read_text(encoding="utf-8"), re.M):
        ids_by_file.setdefault(m, []).append(f.name)
for m, fs in ids_by_file.items():
    if len(fs) > 1: errors.append(f"id {m} 在多個套件重複定義: {fs}")

pages = {p["id"] for p in cfg["lvgl"]["pages"]}
for m in sorted(set(re.findall(r"lvgl\.page\.(?:show|is_showing): (\w+)", txt)) - pages): errors.append(f"頁面 {m} 不存在")
if "home" not in pages: errors.append("缺少 home 頁面")
scripts = {s["id"] for s in cfg["script"]}
called = set(re.findall(r"script\.execute: (\w+)", txt)) | set(re.findall(r"script\.execute:\n\s+id: (\w+)", txt))
for m in sorted(called - scripts): errors.append(f"腳本 {m} 不存在")
imgs = {i["id"] for i in cfg["image"]}
for m in sorted(set(re.findall(r"^\s+src: (\w+)", txt, re.M)) - imgs): errors.append(f"圖片 {m} 未宣告")
for f in re.findall(r"file: assets/(\w+\.png)", txt):
    if not (root / "assets" / f).exists(): errors.append(f"缺少圖檔 assets/{f}")
fonts = {f["id"]: f["glyphs"] for f in cfg["font"]}
for m in sorted(set(re.findall(r"text_font: (font_\w+)", txt)) - set(fonts)): errors.append(f"字型 {m} 未宣告")
screen = "\n".join(l for f in pkg_files if f.name[:2] in ("03", "04", "05") for l in f.read_text(encoding="utf-8").splitlines() if "glyphs:" not in l)   # 會顯示在螢幕上的套件
body = screen + (root / "logic" / "helpers.h").read_text(encoding="utf-8")
need = set(c for lit in re.findall(r'"([^"\n]*)"', body) for c in lit if "\u4e00" <= c <= "\u9fff")
# 只檢查會顯示在螢幕上的字串: 排除 HA 實體名稱 (name: "...") 與選單選項
need_screen = set(c for lit in re.findall(r'"([^"\n]*)"', re.sub(r'name: "[^"\n]*"', '', re.sub(r'^\s*- "[^"\n]*"$', '', screen, flags=re.M)) + (root / "logic" / "helpers.h").read_text(encoding="utf-8")) for c in lit if "\u4e00" <= c <= "\u9fff")
for fid, g in fonts.items():
    miss = need_screen - set(g)
    if miss: errors.append(f"{fid} 缺字: {''.join(sorted(miss))}")
wids = re.findall(r"^\s+id: (\w+)\n\s+(?:x|src|align|width):", txt, re.M)
dup = {w for w in wids if wids.count(w) > 1}
if dup: errors.append(f"widget id 重複: {sorted(dup)}")
for key in ("name", "friendly_name", "version"):
    if key not in main.get("substitutions", {}): errors.append(f"主檔缺少 substitutions.{key}")
for sub in sorted(set(re.findall(r"\$\{(\w+)\}", txt)) - set(main.get("substitutions", {}))):
    errors.append(f"substitutions 沒有定義 ${{{sub}}}")
print(f"套件 {len(pkg_files)} 個 / 頁面 {len(pages)} / 腳本 {len(scripts)} / 圖片 {len(imgs)} / 中文字 {len(need)} 個")
print("全部通過" if not errors else "\n".join("錯誤: " + e for e in errors))
sys.exit(1 if errors else 0)
