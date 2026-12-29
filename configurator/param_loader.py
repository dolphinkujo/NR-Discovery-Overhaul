"""
Generic Nightreign regulation.bin / FMG dynamic catalog loader and
same-name variant merger. Contains zero third-party mod hardcoding.
"""
from __future__ import annotations

import ctypes
import json
import os
import re
import struct
import zlib
from collections import defaultdict
from dataclasses import dataclass, field

try:
    import zstandard as zstd
except ImportError:
    zstd = None

try:
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
except ImportError:
    Cipher = algorithms = modes = None

NR_REGULATION_KEY = bytes.fromhex(
    "9a8ee90c4c01a43168a17d9d75e4a7d02107ebcf43d5acb0554f941601b57918"
)

COMMON_GAME_OODLE_PATHS = [
    r"D:\Steam\steamapps\common\ELDEN RING NIGHTREIGN\Game\oo2core_9_win64.dll",
    r"C:\Program Files (x86)\Steam\steamapps\common\ELDEN RING NIGHTREIGN\Game\oo2core_9_win64.dll",
    r"E:\Steam\steamapps\common\ELDEN RING NIGHTREIGN\Game\oo2core_9_win64.dll",
    r"C:\Steam\steamapps\common\ELDEN RING NIGHTREIGN\Game\oo2core_9_win64.dll",
]


@dataclass
class VariantItem:
    id: int
    raw_name: str
    value: str
    info: str
    pools: list[int] = field(default_factory=list)


def _parse_numeric_magnitude(val: str) -> float | None:
    if not val:
        return None
    m = re.search(r"[+\-]?(\d+(?:\.\d+)?)", val)
    return float(m.group(1)) if m else None


@dataclass
class MergedGroup:
    group_name: str
    ids: list[int]
    values: list[str]
    info: str
    variants: list[VariantItem]
    pools: list[int]

    @property
    def summary_values(self) -> str:
        uniq = []
        for v in self.values:
            if v and v not in uniq:
                uniq.append(v)
        if uniq:
            return " / ".join(uniq)
        if len(self.ids) > 1:
            return f"共 {len(self.ids)} 个档位"
        return ""

    def highest_value_variants(self) -> list[VariantItem]:
        scored = [(_parse_numeric_magnitude(v.value), v.id, v) for v in self.variants]
        with_num = [x for x in scored if x[0] is not None]
        if len(with_num) >= 2:
            max_num = max(x[0] for x in with_num)
            best = [x[2] for x in with_num if x[0] == max_num]
            if best:
                return best
        return list(self.variants)

    def highest_value_ids(self) -> list[int]:
        return [v.id for v in self.highest_value_variants()]

    def highest_value_summary(self) -> str:
        best = self.highest_value_variants()
        uniq = []
        for v in best:
            if v.value and v.value not in uniq:
                uniq.append(v.value)
        if uniq:
            return " / ".join(uniq)
        return self.summary_values


def build_lower_to_higher_pairs(groups: list[MergedGroup]) -> list[int]:
    """Return flat [low_id, high_id, ...] pairs for multi-tier groups with distinct numeric values."""
    pairs: list[int] = []
    for g in groups:
        scored = [(_parse_numeric_magnitude(v.value), v.id, v) for v in g.variants]
        with_num = [x for x in scored if x[0] is not None]
        if len(with_num) < 2:
            continue
        max_num = max(x[0] for x in with_num)
        high_candidates = [x[1] for x in with_num if x[0] == max_num]
        if not high_candidates:
            continue
        high_id = max(high_candidates)
        for num, vid, _ in with_num:
            if num < max_num and vid != high_id:
                pairs.extend([vid, high_id])
    return pairs


def normalize_group_name(name: str) -> tuple[str, str]:
    """Merge same-effect items with different numeric suffixes; return (base_name, extracted_suffix)."""
    s = name.strip()
    if not s:
        return s, ""
    trans = str.maketrans("＋－０１２３４５６７８９％（）", "+-0123456789%()")
    s_norm = s.translate(trans)
    m = re.search(r"\s*\(([+\-]?\d+(?:\.\d+)?%?)\)\s*$", s_norm)
    if m:
        return (s_norm[: m.start()].strip() or s), m.group(1)
    m = re.search(r"\s*([+\-]\d+(?:\.\d+)?%?)\s*$", s_norm)
    if m:
        return (s_norm[: m.start()].strip() or s), m.group(1)
    return s_norm or s, ""


def merge_entries_by_name(entries: list[dict]) -> list[MergedGroup]:
    buckets: dict[str, list[VariantItem]] = defaultdict(list)
    for e in entries:
        raw_name = str(e.get("name", "")).strip() or f"ID {e['id']}"
        gname, suffix_val = normalize_group_name(raw_name)
        val = str(e.get("value", "")).strip() or suffix_val
        buckets[gname].append(
            VariantItem(
                id=int(e["id"]),
                raw_name=raw_name,
                value=val,
                info=str(e.get("info", "")).strip(),
                pools=[int(p) for p in e.get("pools", [])],
            )
        )

    groups: list[MergedGroup] = []
    for gname, items in buckets.items():
        items.sort(key=lambda x: x.id)
        ids = [x.id for x in items]
        values = [x.value for x in items if x.value]
        info = next((x.info for x in items if x.info), "")
        pool_set = sorted({p for x in items for p in x.pools})
        groups.append(
            MergedGroup(
                group_name=gname,
                ids=ids,
                values=values,
                info=info,
                variants=items,
                pools=pool_set,
            )
        )

    groups.sort(key=lambda g: (g.ids[0] if g.ids else 0, g.group_name))
    return groups


# ============================================================
# Binary parsers (regulation.bin AES/DCX/BND4, PARAM, FMG)
# ============================================================
def _find_oodle_dll(extra_dirs: list[str] | None = None) -> str | None:
    candidates = []
    if extra_dirs:
        for d in extra_dirs:
            if d:
                candidates.append(os.path.join(d, "oo2core_9_win64.dll"))
                parent = os.path.dirname(d)
                if parent:
                    candidates.append(os.path.join(parent, "oo2core_9_win64.dll"))
    candidates.extend(COMMON_GAME_OODLE_PATHS)
    for p in candidates:
        if os.path.isfile(p):
            return p
    return None


def _decompress_dcx(data: bytes, oodle_path: str | None = None) -> bytes:
    if data[:4] != b"DCX\x00":
        return data
    dcs_pos = data.find(b"DCS\x00")
    dcp_pos = data.find(b"DCP\x00")
    dca_pos = data.find(b"DCA\x00")
    if dcs_pos < 0 or dcp_pos < 0 or dca_pos < 0:
        raise ValueError("Invalid DCX container header")
    uncomp_size, comp_size = struct.unpack_from(">II", data, dcs_pos + 4)
    algo = data[dcp_pos + 4 : dcp_pos + 8]
    dca_size = struct.unpack_from(">I", data, dca_pos + 4)[0]
    payload_offset = dca_pos + dca_size
    payload = data[payload_offset : payload_offset + comp_size]

    if algo == b"ZSTD":
        if zstd is None:
            raise RuntimeError("Missing Python package 'zstandard' required to unpack regulation.bin")
        return zstd.ZstdDecompressor().decompress(payload, max_output_size=uncomp_size + 4096)
    if algo == b"DFLT":
        return zlib.decompress(payload)
    if algo == b"KRAK":
        if not oodle_path or not os.path.isfile(oodle_path):
            raise RuntimeError("Missing oo2core_9_win64.dll for KRAK decompression")
        oodle = ctypes.CDLL(oodle_path)
        oodle.OodleLZ_Decompress.argtypes = [
            ctypes.c_char_p, ctypes.c_ssize_t,
            ctypes.c_char_p, ctypes.c_ssize_t,
            ctypes.c_int, ctypes.c_int, ctypes.c_int,
            ctypes.c_void_p, ctypes.c_ssize_t,
            ctypes.c_void_p, ctypes.c_void_p,
            ctypes.c_void_p, ctypes.c_ssize_t,
            ctypes.c_int,
        ]
        oodle.OodleLZ_Decompress.restype = ctypes.c_ssize_t
        out = ctypes.create_string_buffer(uncomp_size)
        res = oodle.OodleLZ_Decompress(
            payload, len(payload), out, uncomp_size,
            1, 0, 0, None, 0, None, None, None, 0, 0
        )
        if res <= 0:
            raise RuntimeError(f"OodleLZ_Decompress failed ({res})")
        return out.raw[:res]
    raise ValueError(f"Unsupported DCX algorithm: {algo!r}")


def _unpack_bnd4_memory(data: bytes) -> dict[str, bytes]:
    if data[:4] != b"BND4":
        raise ValueError("Not a BND4 archive")
    file_count = struct.unpack_from("<i", data, 0x0C)[0]
    header_size = struct.unpack_from("<q", data, 0x10)[0]
    file_header_size = struct.unpack_from("<q", data, 0x20)[0]
    unicode_flag = data[0x30] != 0

    out: dict[str, bytes] = {}
    pos = header_size
    for i in range(file_count):
        off = pos + i * file_header_size
        comp_sz = struct.unpack_from("<q", data, off + 8)[0]
        if file_header_size == 0x24:
            data_off = struct.unpack_from("<I", data, off + 0x18)[0]
            name_off = struct.unpack_from("<I", data, off + 0x20)[0]
        elif file_header_size == 0x1C:
            data_off = struct.unpack_from("<I", data, off + 0x10)[0]
            name_off = struct.unpack_from("<I", data, off + 0x18)[0]
        else:
            continue
        if unicode_flag:
            end = name_off
            while end + 1 < len(data) and data[end : end + 2] != b"\x00\x00":
                end += 2
            name = data[name_off:end].decode("utf-16le", errors="replace")
        else:
            end = data.find(b"\x00", name_off)
            name = data[name_off:end].decode("shift-jis", errors="replace")
        base_name = os.path.basename(name.replace("\\", "/"))
        out[base_name] = data[data_off : data_off + comp_sz]
    return out


def _parse_param_rows(data: bytes) -> list[tuple[int, int]]:
    row_count = struct.unpack_from("<H", data, 0x0A)[0]
    fmt2d = data[0x2D]
    header_end = 0x40 if (fmt2d & 0x04) else 0x30
    row_hdr_size = 24 if (fmt2d & 0x04) else 12
    rows: list[tuple[int, int]] = []
    for i in range(row_count):
        off = header_end + i * row_hdr_size
        if row_hdr_size == 24:
            row_id, data_off, _ = struct.unpack_from("<qqq", data, off)
        else:
            row_id, data_off, _ = struct.unpack_from("<iii", data, off)
        rows.append((row_id, data_off))
    return rows


def _parse_fmg(data: bytes) -> dict[int, str]:
    ver = data[2]
    group_count = struct.unpack_from("<i", data, 0x0C)[0]
    if ver == 2:
        str_off_table = struct.unpack_from("<q", data, 0x18)[0]
        grp_pos, grp_stride, off_stride = 0x28, 16, 8
    else:
        str_off_table = struct.unpack_from("<i", data, 0x14)[0]
        grp_pos, grp_stride, off_stride = 0x1C, 12, 4

    result: dict[int, str] = {}
    for g in range(group_count):
        first_idx, first_id, last_id = struct.unpack_from("<iii", data, grp_pos + g * grp_stride)
        for idx_off in range(last_id - first_id + 1):
            tid = first_id + idx_off
            sidx = first_idx + idx_off
            if off_stride == 8:
                soff = struct.unpack_from("<q", data, str_off_table + sidx * 8)[0]
            else:
                soff = struct.unpack_from("<i", data, str_off_table + sidx * 4)[0]
            if soff <= 0 or soff >= len(data):
                continue
            end = soff
            while end + 1 < len(data) and data[end : end + 2] != b"\x00\x00":
                end += 2
            text = data[soff:end].decode("utf-16le", errors="replace")
            if text:
                result[tid] = text
    return result


def _format_val(val: int, is_pct: bool, ignore: bool) -> str:
    if ignore or val == 0:
        return ""
    if is_pct:
        return f"+{val}%" if val > 0 else f"{val}%"
    return f"+{val}" if val > 0 else f"{val}"


def find_regulation_in_dir(root_dir: str) -> str | None:
    """Locate regulation.bin inside a user-selected game or mod folder."""
    direct = os.path.join(root_dir, "regulation.bin")
    if os.path.isfile(direct):
        return direct
    # Search up to depth 9 (skipping heavy unrelated launcher/runtime folders)
    root_depth = root_dir.rstrip("\\/").count(os.sep)
    skip_tokens = ("backup", "cache", "webview", "runtime", "skins", "diagnostics", "crashdump", "node_modules")
    best: list[tuple[int, str]] = []
    for cur, dirs, files in os.walk(root_dir):
        depth = cur.rstrip("\\/").count(os.sep) - root_depth
        dirs[:] = [
            d for d in dirs
            if not d.startswith(".")
            and not any(tok in d.lower() for tok in skip_tokens)
            and depth < 9
        ]
        if "regulation.bin" in files:
            p = os.path.join(cur, "regulation.bin")
            best.append((os.path.getsize(p), p))
    if not best:
        return None
    # Prefer the largest regulation.bin when a launcher folder contains both small/main packages
    best.sort(key=lambda x: x[0], reverse=True)
    return best[0][1]


def load_vanilla_catalog(vanilla_json_path: str) -> tuple[list[MergedGroup], list[MergedGroup], dict[int, str], dict[int, str]]:
    with open(vanilla_json_path, "r", encoding="utf-8") as f:
        obj = json.load(f)
    buff_groups = merge_entries_by_name(obj.get("dormant_buffs", []))
    wep_groups = merge_entries_by_name(obj.get("weapon_effects", []))
    v_names = {int(k): v for k, v in obj.get("vanilla_text_names", {}).items()}
    v_infos = {int(k): v for k, v in obj.get("vanilla_text_infos", {}).items()}
    return buff_groups, wep_groups, v_names, v_infos


def load_catalog_from_directory(
    folder_path: str,
    vanilla_json_path: str,
    oodle_hint_dir: str | None = None,
) -> tuple[list[MergedGroup], list[MergedGroup], dict]:
    """Locate regulation.bin inside a folder (or accept a file path directly) and parse it."""
    if os.path.isfile(folder_path):
        return load_catalog_from_regulation_file(folder_path, vanilla_json_path, oodle_hint_dir)
    reg_path = find_regulation_in_dir(folder_path)
    if not reg_path:
        raise FileNotFoundError(f"在该目录下未找到 regulation.bin：{folder_path}")
    return load_catalog_from_regulation_file(reg_path, vanilla_json_path, oodle_hint_dir, extra_search_dir=folder_path)


def load_catalog_from_regulation_file(
    reg_path: str,
    vanilla_json_path: str,
    oodle_hint_dir: str | None = None,
    extra_search_dir: str | None = None,
) -> tuple[list[MergedGroup], list[MergedGroup], dict]:
    """
    Dynamically unpack a user-selected regulation.bin (and sibling msg/zhocn/*.msgbnd.dcx
    if present) in memory, returning merged buff & weapon groups.
    """
    _, _, base_names, base_infos = load_vanilla_catalog(vanilla_json_path)

    if not os.path.isfile(reg_path):
        raise FileNotFoundError(f"未找到文件：{reg_path}")
    reg_dir = os.path.dirname(os.path.abspath(reg_path))
    oodle_dirs = [reg_dir, extra_search_dir or "", oodle_hint_dir or "", os.path.dirname(vanilla_json_path)]

    with open(reg_path, "rb") as f:
        raw_reg = f.read()

    if raw_reg[:4] == b"BND4":
        bnd_bytes = raw_reg
    elif raw_reg[:4] == b"DCX\x00":
        bnd_bytes = _decompress_dcx(raw_reg, _find_oodle_dll(oodle_dirs))
    else:
        if Cipher is None:
            raise RuntimeError("缺少 Python cryptography 库，无法解密 regulation.bin")
        iv = raw_reg[:16]
        ct = raw_reg[16:]
        if len(ct) % 16 != 0:
            ct += b"\x00" * (16 - len(ct) % 16)
        dec = Cipher(algorithms.AES(NR_REGULATION_KEY), modes.CBC(iv)).decryptor()
        plain = dec.update(ct) + dec.finalize()
        bnd_bytes = _decompress_dcx(plain, _find_oodle_dll(oodle_dirs))

    params = _unpack_bnd4_memory(bnd_bytes)
    required = [
        "PermanentBuffParam.param",
        "AttachEffectParam.param",
        "ItemTableParam.param",
        "AttachEffectTableParam.param",
    ]
    for req in required:
        if req not in params:
            raise ValueError(f"regulation.bin 中缺少必要参数表: {req}")

    # Optional: load localized FMGs from sibling msg/zhocn (or msg/zhotw, msg/engus) next to regulation.bin
    names_pb = dict(base_names)
    infos_pb = dict(base_infos)
    names_ae = dict(base_names)
    infos_ae = dict(base_infos)
    names_goods = dict(base_names)
    infos_goods = dict(base_infos)
    loaded_msg_lang = None
    oodle_path = _find_oodle_dll(oodle_dirs)

    for lang in ("zhocn", "zhotw", "engus"):
        msg_file = os.path.join(reg_dir, "msg", lang, "item_dlc01.msgbnd.dcx")
        if not os.path.isfile(msg_file):
            msg_file = os.path.join(reg_dir, "msg", lang, "item.msgbnd.dcx")
        if os.path.isfile(msg_file):
            try:
                with open(msg_file, "rb") as f:
                    raw_msg = _decompress_dcx(f.read(), oodle_path)
                fmgs = _unpack_bnd4_memory(raw_msg)
                for suffix in ("", "_dlc01"):
                    if f"PermanentBuffName{suffix}.fmg" in fmgs:
                        names_pb.update(_parse_fmg(fmgs[f"PermanentBuffName{suffix}.fmg"]))
                    if f"PermanentBuffInfo{suffix}.fmg" in fmgs:
                        infos_pb.update(_parse_fmg(fmgs[f"PermanentBuffInfo{suffix}.fmg"]))
                    if f"AttachEffectName{suffix}.fmg" in fmgs:
                        names_ae.update(_parse_fmg(fmgs[f"AttachEffectName{suffix}.fmg"]))
                    if f"AttachEffectInfo{suffix}.fmg" in fmgs:
                        infos_ae.update(_parse_fmg(fmgs[f"AttachEffectInfo{suffix}.fmg"]))
                    if f"GoodsName{suffix}.fmg" in fmgs:
                        names_goods.update(_parse_fmg(fmgs[f"GoodsName{suffix}.fmg"]))
                    if f"GoodsInfo{suffix}.fmg" in fmgs:
                        infos_goods.update(_parse_fmg(fmgs[f"GoodsInfo{suffix}.fmg"]))
                loaded_msg_lang = lang
                break
            except Exception:
                pass

    # Parse PermanentBuffParam
    pb_bytes = params["PermanentBuffParam.param"]
    pb_map: dict[int, tuple[int, bool, bool]] = {}
    for rid, off in _parse_param_rows(pb_bytes):
        b_disp, ign, fmt, _ = struct.unpack_from("<4B", pb_bytes, off + 12)
        num_val = struct.unpack_from("<i", pb_bytes, off + 16)[0]
        pb_map[rid] = (num_val, fmt == 1, bool(ign))

    # Parse AttachEffectParam
    ae_bytes = params["AttachEffectParam.param"]
    ae_map: dict[int, tuple[int, int, bool, bool, bool]] = {}
    for rid, off in _parse_param_rows(ae_bytes):
        text_id = struct.unpack_from("<i", ae_bytes, off + 28)[0]
        flags, is_debuff, is_lower, ign_val, disp_pct = struct.unpack_from("<5B", ae_bytes, off + 32)
        disp_val = struct.unpack_from("<i", ae_bytes, off + 48)[0]
        ae_map[rid] = (text_id, disp_val, bool(is_debuff), bool(disp_pct), bool(ign_val))

    # Collect referenced ItemTable IDs from ItemLotParam_enemy & ItemLotParam_map
    referenced_it: set[int] = set()
    for lot_name in ("ItemLotParam_enemy.param", "ItemLotParam_map.param"):
        if lot_name not in params:
            continue
        ldata = params[lot_name]
        for _, off in _parse_param_rows(ldata):
            ids = struct.unpack_from("<8i", ldata, off)
            cats = struct.unpack_from("<8i", ldata, off + 32)
            for j in range(8):
                if cats[j] == 7 and ids[j] > 0:
                    referenced_it.add(ids[j])

    # Parse ItemTableParam -> discover all active Dormant Power Buff pools generically
    it_bytes = params["ItemTableParam.param"]
    it_groups: dict[int, list[tuple[int, int, int]]] = defaultdict(list)
    for rid, off in _parse_param_rows(it_bytes):
        cat, iid, w = struct.unpack_from("<iiH", it_bytes, off + 4)
        if w > 0:
            it_groups[rid].append((cat, iid, w))
            if cat == 7 and iid > 0:
                referenced_it.add(iid)

    buff_entries: dict[int, dict] = {}
    buff_pools: dict[int, set[int]] = defaultdict(set)
    active_buff_pool_ids: list[int] = []

    for tid, ents in it_groups.items():
        if tid == 4200000 or len(ents) < 2:
            continue
        pb_hits = sum(1 for c, iid, _ in ents if c == 1 and iid in pb_map)
        is_buff_pool = (pb_hits * 2 >= len(ents)) and (
            tid in referenced_it or (4200100 <= tid <= 4200399)
        )
        if not is_buff_pool:
            continue
        active_buff_pool_ids.append(tid)
        for cat, iid, w in ents:
            if cat != 1:
                continue
            buff_pools[iid].add(tid)
            if iid in buff_entries:
                continue
            name = names_pb.get(iid, "")
            info = infos_pb.get(iid, "")
            if not name and iid in ae_map and ae_map[iid][0] > 0:
                text_id = ae_map[iid][0]
                name = names_pb.get(text_id, "") or names_ae.get(text_id, "")
                info = info or infos_pb.get(text_id, "") or infos_ae.get(text_id, "")
            if not name:
                base_id = (iid // 10) * 10
                for cand in range(iid - 1, base_id - 1, -1):
                    if cand in names_pb:
                        name = names_pb[cand]
                        info = info or infos_pb.get(cand, "")
                        break
            if not name:
                base_id = (iid // 10) * 10
                name = names_ae.get(iid, "") or names_ae.get(base_id, "") or names_goods.get(iid, "")
                info = info or infos_ae.get(iid, "") or infos_ae.get(base_id, "") or infos_goods.get(iid, "")
            val_s = ""
            if iid in pb_map:
                val_s = _format_val(*pb_map[iid])
            elif iid in ae_map:
                _, dv, _, dp, ig = ae_map[iid]
                val_s = _format_val(dv, dp, ig)
            buff_entries[iid] = {
                "id": iid,
                "name": name.strip() or f"Buff {iid}",
                "value": val_s,
                "info": info.replace("\n", " ").strip(),
            }

    for iid, obj in buff_entries.items():
        obj["pools"] = sorted(buff_pools[iid])

    # Parse AttachEffectTableParam -> collect all active non-curse weapon passive effects
    aet_bytes = params["AttachEffectTableParam.param"]
    aet_groups: dict[int, list[tuple[int, int]]] = defaultdict(list)
    for rid, off in _parse_param_rows(aet_bytes):
        ae_id, w, w_dlc = struct.unpack_from("<iHh", aet_bytes, off + 4)
        eff_w = w_dlc if w_dlc >= 0 else w
        if ae_id > 0 and eff_w > 0:
            aet_groups[rid].append((ae_id, eff_w))

    curse_tables = {610000000, 620000000, 630000000}
    wep_entries: dict[int, dict] = {}
    wep_pools: dict[int, set[int]] = defaultdict(set)
    max_detected_tier = 3

    for tid, ents in aet_groups.items():
        if tid < 501000000 or tid in curse_tables or len(ents) <= 1:
            continue
        is_std_deep = (501000000 <= tid <= 501600900) or (505000000 <= tid <= 505600900)
        is_bless = 810000000 <= tid <= 814999999
        is_special = 601000000 <= tid <= 603999999
        if not (is_std_deep or is_bless or is_special):
            continue
        if is_std_deep:
            tier_num = ((tid % 1000) // 100) + 1
            if tier_num > max_detected_tier:
                max_detected_tier = tier_num
        for ae_id, _ in ents:
            if ae_id in ae_map and ae_map[ae_id][2]:  # skip debuffs
                continue
            wep_pools[ae_id].add(tid)
            if ae_id in wep_entries:
                continue
            text_id, dv, _, dp, ig = ae_map.get(ae_id, (-1, 0, False, False, True))
            name = ""
            info = ""
            if text_id > 0:
                name = names_ae.get(text_id, "")
                info = infos_ae.get(text_id, "")
            if not name:
                name = names_ae.get(ae_id, "")
                info = info or infos_ae.get(ae_id, "")
            wep_entries[ae_id] = {
                "id": ae_id,
                "name": name.strip() or f"词条 {ae_id}",
                "value": _format_val(dv, dp, ig),
                "info": info.replace("\n", " ").strip(),
            }

    for ae_id, obj in wep_entries.items():
        obj["pools"] = sorted(wep_pools[ae_id])[:8]

    buff_groups = merge_entries_by_name(list(buff_entries.values()))
    wep_groups = merge_entries_by_name(list(wep_entries.values()))
    meta = {
        "regulation_path": reg_path,
        "msg_lang": loaded_msg_lang or "vanilla_fallback",
        "buff_pool_count": len(active_buff_pool_ids),
        "raw_buff_count": len(buff_entries),
        "raw_weapon_count": len(wep_entries),
        "max_weapon_tier": max_detected_tier,
        "active_buff_pools": sorted(active_buff_pool_ids),
    }
    return buff_groups, wep_groups, meta
