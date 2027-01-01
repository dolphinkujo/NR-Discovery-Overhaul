"""
NR Discovery Overhaul - Desktop Configurator
Standalone single-file EXE & Python script GUI.
"""
from __future__ import annotations

import ctypes
import json
import os
import re
import sys
import time
import tkinter as tk
from tkinter import filedialog, font as tkfont, messagebox, ttk

IS_FROZEN = bool(getattr(sys, "frozen", False))
if IS_FROZEN:
    BUNDLE_DIR = getattr(sys, "_MEIPASS", os.path.dirname(sys.executable))
    APP_DIR = os.path.dirname(os.path.abspath(sys.executable))
    VANILLA_JSON = os.path.join(BUNDLE_DIR, "vanilla_catalog.json")
    UI_STATE_JSON = os.path.join(APP_DIR, "nr_configurator_state.json")
else:
    SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
    if SCRIPT_DIR not in sys.path:
        sys.path.insert(0, SCRIPT_DIR)
    BUNDLE_DIR = SCRIPT_DIR
    APP_DIR = os.path.dirname(SCRIPT_DIR)
    VANILLA_JSON = os.path.join(SCRIPT_DIR, "vanilla_catalog.json")
    UI_STATE_JSON = os.path.join(SCRIPT_DIR, "ui_state.json")

from param_loader import (
    MergedGroup,
    build_lower_to_higher_pairs,
    load_catalog_from_directory,
    load_catalog_from_regulation_file,
)

TOML_PATH = os.path.join(APP_DIR, "nr_discovery_overhaul.toml")
STATE_FILE_PATH = os.path.join(APP_DIR, "nr_discovery_overhaul_state.json")
CMD_FILE_PATH = os.path.join(APP_DIR, "nr_discovery_overhaul_cmd.txt")
LOG_FILE_PATH = os.path.join(APP_DIR, "nr_discovery_overhaul.log")

# Color palette (muted obsidian & antique gold)
BG_MAIN = "#16161A"
BG_PANEL = "#1F2026"
BG_CARD = "#191B22"
BG_ROW = "#24262E"
BG_ROW_ALT = "#202229"
BG_ROW_SEL = "#342F22"
BG_INPUT = "#121318"
FG_TEXT = "#EAE6DF"
FG_MUTED = "#9A968E"
GOLD = "#D4AF6A"
GOLD_DIM = "#8E7340"
ACCENT_GREEN = "#5BB98C"
ACCENT_ORANGE = "#E09B54"
ACCENT_GRAY = "#6C707D"
BORDER_CLR = "#32343F"

PARTY_MODE_MAX = "全队最高"
PARTY_MODE_SELF = "仅本人"


def get_shared_dir() -> str:
    local_app = os.environ.get("LOCALAPPDATA")
    if not local_app:
        return ""
    return os.path.join(local_app, "NRDiscoveryOverhaul")


def register_active_data_dir():
    """
    Publish APP_DIR to %LOCALAPPDATA%\\NRDiscoveryOverhaul\\active_dir.txt so that
    even if a mod launcher copies nr_discovery_overhaul.dll into an isolated folder,
    the DLL still binds to this configurator's config and live telemetry.
    """
    ptr_dir = get_shared_dir()
    if not ptr_dir:
        return
    try:
        os.makedirs(ptr_dir, exist_ok=True)
        ptr_file = os.path.join(ptr_dir, "active_dir.txt")
        with open(ptr_file, "w", encoding="utf-8") as f:
            f.write(APP_DIR + "\n")
    except Exception:
        pass


def default_toml_settings() -> dict:
    return {
        "general": {
            "enabled": True,
            "base_discovery": 100.0,
            "cap_discovery": 350.0,
            "curve_exponent": 0.50,
            "team_max_discovery": True,
            "auto_reload_config": True,
        },
        "dormant_power": {
            "enabled": True,
            "max_target_hit_chance": 1.00,
            "enable_pool_upgrade": True,
            "upgrade_target_table_id": 4200300,
            "max_blue_to_purple_pool_chance": 0.85,
            "max_special_to_numeric_pool_chance": 0.85,
            "cross_pool_whitelist_redirect": True,
            "max_cross_pool_redirect_chance": 1.00,
            "whitelist_buff_ids": [],
            "same_name_tier_pairs": [],
        },
        "weapon_passive": {
            "enabled": True,
            "allow_cross_rarity": True,
            "max_tier1_to_tier2_chance": 0.85,
            "tier3_jump_threshold": 300.0,
            "max_tier1_to_tier3_chance": 0.85,
            "max_tier2_to_tier3_chance": 1.00,
            "allow_extended_tiers": True,
            "max_extended_tier_chance": 1.00,
            "enable_effect_weighting": True,
            "max_effect_hit_chance": 1.00,
            "whitelist_effect_ids": [],
        },
        "debug": {
            "enabled": True,
            "verbose_log": True,
            "enable_hotkeys": False,
        },
    }


def load_toml(path: str) -> dict:
    cfg = default_toml_settings()
    if not os.path.isfile(path):
        return cfg
    with open(path, "r", encoding="utf-8") as f:
        lines = f.readlines()

    section = ""
    collecting = False
    arr_key = ""
    arr_buf = ""

    def apply(sec: str, key: str, raw: str):
        if sec not in cfg or key not in cfg[sec]:
            return
        cur = cfg[sec][key]
        val = raw.strip()
        if isinstance(cur, bool):
            cfg[sec][key] = val.lower() in ("true", "1")
        elif isinstance(cur, int):
            try:
                cfg[sec][key] = int(val)
            except ValueError:
                pass
        elif isinstance(cur, float):
            try:
                cfg[sec][key] = float(val)
            except ValueError:
                pass
        elif isinstance(cur, list):
            nums = [int(x) for x in re.findall(r"-?\d+", val)]
            cfg[sec][key] = nums

    for line in lines:
        clean = line.split("#", 1)[0].strip()
        if not clean:
            continue
        if collecting:
            arr_buf += " " + clean
            if "]" in clean:
                apply(section, arr_key, arr_buf)
                collecting = False
                arr_key = ""
                arr_buf = ""
            continue
        if clean.startswith("[") and clean.endswith("]"):
            section = clean[1:-1].strip()
            continue
        if "=" not in clean:
            continue
        k, v = [p.strip() for p in clean.split("=", 1)]
        if v.startswith("[") and "]" not in v:
            collecting = True
            arr_key = k
            arr_buf = v
            continue
        apply(section, k, v)
    return cfg


def format_int_array(ids: list[int], per_line: int = 8, dedup_sort: bool = True) -> str:
    items = sorted(set(ids)) if dedup_sort else list(ids)
    if not items:
        return "[]"
    lines = ["["]
    for i in range(0, len(items), per_line):
        chunk = ", ".join(str(x) for x in items[i : i + per_line])
        comma = "," if i + per_line < len(items) else ""
        lines.append(f"  {chunk}{comma}")
    lines.append("]")
    return "\n".join(lines)


def save_toml(path: str, cfg: dict):
    b = lambda v: "true" if v else "false"
    g = cfg["general"]
    d = cfg["dormant_power"]
    w = cfg["weapon_passive"]
    dbg = cfg["debug"]
    content = f"""# ============================================================
# NR Discovery Overhaul 配置文件
# 保存后局内约 1 秒自动热重载
# ============================================================

[general]
enabled = true
base_discovery = {g["base_discovery"]:.1f}
cap_discovery = {g["cap_discovery"]:.1f}
curve_exponent = {g["curve_exponent"]:.2f}
team_max_discovery = {b(g["team_max_discovery"])}
auto_reload_config = true

[dormant_power]
enabled = {b(d["enabled"])}
max_target_hit_chance = {d["max_target_hit_chance"]:.2f}
enable_pool_upgrade = {b(d["enable_pool_upgrade"])}
upgrade_target_table_id = {int(d["upgrade_target_table_id"])}
max_blue_to_purple_pool_chance = {d["max_blue_to_purple_pool_chance"]:.2f}
max_special_to_numeric_pool_chance = {d["max_special_to_numeric_pool_chance"]:.2f}
cross_pool_whitelist_redirect = {b(d["cross_pool_whitelist_redirect"])}
max_cross_pool_redirect_chance = {d["max_cross_pool_redirect_chance"]:.2f}
whitelist_buff_ids = {format_int_array(d["whitelist_buff_ids"])}
same_name_tier_pairs = {format_int_array(d.get("same_name_tier_pairs", []), per_line=8, dedup_sort=False)}

[weapon_passive]
enabled = {b(w["enabled"])}
allow_cross_rarity = {b(w["allow_cross_rarity"])}
max_tier1_to_tier2_chance = {w["max_tier1_to_tier2_chance"]:.2f}
tier3_jump_threshold = {w["tier3_jump_threshold"]:.1f}
max_tier1_to_tier3_chance = {w["max_tier1_to_tier3_chance"]:.2f}
max_tier2_to_tier3_chance = {w["max_tier2_to_tier3_chance"]:.2f}
allow_extended_tiers = {b(w["allow_extended_tiers"])}
max_extended_tier_chance = {w["max_extended_tier_chance"]:.2f}
enable_effect_weighting = {b(w["enable_effect_weighting"])}
max_effect_hit_chance = {w["max_effect_hit_chance"]:.2f}
whitelist_effect_ids = {format_int_array(w["whitelist_effect_ids"])}

[debug]
enabled = {b(dbg["enabled"])}
verbose_log = {b(dbg["verbose_log"])}
enable_hotkeys = false
"""
    with open(path, "w", encoding="utf-8") as f:
        f.write(content)


def send_dll_command(cmd_line: str) -> None:
    shared_dir = get_shared_dir()
    if shared_dir:
        os.makedirs(shared_dir, exist_ok=True)
        target = os.path.join(shared_dir, "cmd.txt")
    else:
        target = CMD_FILE_PATH
    tmp = target + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(cmd_line.strip() + "\n")
    os.replace(tmp, target)


def _read_state_file(path: str) -> tuple[bool, dict | None]:
    if not path or not os.path.isfile(path):
        return False, None
    try:
        with open(path, "r", encoding="utf-8") as f:
            data = json.load(f)
        ts_ms = int(data.get("ts_ms", 0))
        now_ms = int(time.time() * 1000)
        is_alive = abs(now_ms - ts_ms) <= 3500
        return is_alive, data
    except Exception:
        return False, None


def read_live_telemetry() -> tuple[bool, dict | None]:
    alive, data = _read_state_file(STATE_FILE_PATH)
    if alive:
        return True, data
    shared_dir = get_shared_dir()
    if shared_dir:
        s_alive, s_data = _read_state_file(os.path.join(shared_dir, "live_state.json"))
        if s_alive:
            return True, s_data
    return False, data


def read_log_tail(max_lines: int = 35) -> str:
    if not os.path.isfile(LOG_FILE_PATH):
        return "暂无日志"
    try:
        with open(LOG_FILE_PATH, "r", encoding="utf-8", errors="replace") as f:
            lines = f.readlines()
        return "".join(lines[-max_lines:]).rstrip() or "暂无日志"
    except Exception as exc:
        return f"读取日志失败：{exc}"


def load_ui_state() -> dict:
    if os.path.isfile(UI_STATE_JSON):
        try:
            with open(UI_STATE_JSON, "r", encoding="utf-8") as f:
                return json.load(f)
        except Exception:
            pass
    return {}


def save_ui_state(state: dict):
    try:
        with open(UI_STATE_JSON, "w", encoding="utf-8") as f:
            json.dump(state, f, ensure_ascii=False, indent=2)
    except Exception:
        pass


def elide_middle(text: str, fnt: tkfont.Font, max_px: int) -> str:
    if max_px <= 40 or fnt.measure(text) <= max_px:
        return text
    prefix = "当前词条库："
    if text.startswith(prefix):
        body = text[len(prefix) :]
        avail = max_px - fnt.measure(prefix + "...")
        if avail <= 24:
            return prefix + "..."
        lo, hi = 1, len(body)
        best = "..."
        while lo <= hi:
            mid = (lo + hi) // 2
            head = max(1, mid // 2)
            tail = max(1, mid - head)
            cand = body[:head] + "..." + body[-tail:]
            if fnt.measure(prefix + cand) <= max_px:
                best = cand
                lo = mid + 1
            else:
                hi = mid - 1
        return prefix + best
    return text


class ConfiguratorApp(tk.Tk):
    def __init__(self):
        super().__init__()
        register_active_data_dir()

        self.title("NR Discovery Overhaul")
        self.geometry("1040x700")
        self.minsize(700, 520)
        self.configure(bg=BG_MAIN)

        self.cfg = load_toml(TOML_PATH)
        self._last_toml_sig = self._get_toml_sig()
        self.ui_state = load_ui_state()

        self.buff_groups: list[MergedGroup] = []
        self.weapon_groups: list[MergedGroup] = []
        self.selected_buff_names: set[str] = set()
        self.selected_weapon_names: set[str] = set()

        self.current_tab = "dormant"  # "dormant" | "weapon" | "monitor" | "settings"
        self.filtered_groups: list[MergedGroup] = []
        self.catalog_loaded = False
        self.loaded_reg_path = ""
        self.full_source_text = "当前词条库：未加载"
        self._last_log_snapshot = ""
        self._last_rebind_ts = 0.0
        self._poll_job = None
        self._hint_labels: list[tk.Label] = []

        self._setup_styles()
        self._build_ui()
        self.bind_all("<MouseWheel>", self._on_global_mousewheel)
        self._load_initial_catalog()
        self._request_rebind_silent()
        self._poll_live_telemetry()

    def _setup_styles(self):
        style = ttk.Style(self)
        try:
            style.theme_use("clam")
        except Exception:
            pass

        self.option_add("*TCombobox*Listbox.background", BG_INPUT)
        self.option_add("*TCombobox*Listbox.foreground", FG_TEXT)
        self.option_add("*TCombobox*Listbox.selectBackground", BG_ROW_SEL)
        self.option_add("*TCombobox*Listbox.selectForeground", GOLD)
        self.option_add("*TCombobox*Listbox.font", ("Microsoft YaHei UI", 9))

        style.configure("TFrame", background=BG_MAIN)
        style.configure("Panel.TFrame", background=BG_PANEL)
        style.configure("TLabel", background=BG_MAIN, foreground=FG_TEXT, font=("Microsoft YaHei UI", 10))
        style.configure("Panel.TLabel", background=BG_PANEL, foreground=FG_TEXT, font=("Microsoft YaHei UI", 10))
        style.configure(
            "Gold.TButton",
            background=GOLD_DIM,
            foreground="#FFFFFF",
            font=("Microsoft YaHei UI", 10, "bold"),
            padding=(12, 6),
            borderwidth=0,
        )
        style.map("Gold.TButton", background=[("active", GOLD), ("pressed", "#A68649")])
        style.configure(
            "Dark.TButton",
            background="#2C2F3A",
            foreground=FG_TEXT,
            font=("Microsoft YaHei UI", 9),
            padding=(10, 6),
            borderwidth=0,
        )
        style.map("Dark.TButton", background=[("active", "#3A3E4D")])
        style.configure(
            "Dark.TCheckbutton",
            background=BG_PANEL,
            foreground=FG_TEXT,
            font=("Microsoft YaHei UI", 10),
        )
        style.map("Dark.TCheckbutton", background=[("active", BG_PANEL)])
        style.configure(
            "Dark.TCombobox",
            fieldbackground=BG_INPUT,
            background="#2C2F3A",
            foreground=GOLD,
            arrowcolor=GOLD,
            bordercolor=BORDER_CLR,
            lightcolor=BORDER_CLR,
            darkcolor=BORDER_CLR,
            padding=(6, 4),
        )
        style.map(
            "Dark.TCombobox",
            fieldbackground=[("readonly", BG_INPUT)],
            foreground=[("readonly", GOLD)],
            selectbackground=[("readonly", BG_INPUT)],
            selectforeground=[("readonly", GOLD)],
        )
        style.configure(
            "Vertical.TScrollbar",
            background="#2E303B",
            troughcolor=BG_MAIN,
            bordercolor=BG_MAIN,
            arrowcolor=FG_MUTED,
        )
        style.configure(
            "Horizontal.TScrollbar",
            background="#2E303B",
            troughcolor=BG_MAIN,
            bordercolor=BG_MAIN,
            arrowcolor=FG_MUTED,
        )
        style.configure(
            "Catalog.Treeview",
            background=BG_ROW,
            foreground=FG_TEXT,
            fieldbackground=BG_ROW,
            rowheight=30,
            borderwidth=0,
            font=("Microsoft YaHei UI", 10),
        )
        style.map(
            "Catalog.Treeview",
            background=[("selected", BG_ROW_SEL)],
            foreground=[("selected", GOLD)],
        )
        style.configure(
            "Catalog.Treeview.Heading",
            background=BG_CARD,
            foreground=GOLD,
            relief="flat",
            borderwidth=0,
            padding=(8, 6),
            font=("Microsoft YaHei UI", 9, "bold"),
        )
        style.map(
            "Catalog.Treeview.Heading",
            background=[("active", BG_CARD)],
            foreground=[("active", GOLD)],
        )

    def _build_ui(self):
        # ===== Top Header Bar (grid keeps right buttons visible at any width) =====
        top = tk.Frame(self, bg=BG_PANEL, height=62, highlightbackground=BORDER_CLR, highlightthickness=1)
        top.pack(fill=tk.X, side=tk.TOP)
        top.pack_propagate(False)
        top.grid_columnconfigure(0, weight=1, minsize=120)
        top.grid_columnconfigure(1, weight=0)
        top.grid_rowconfigure(0, weight=1)

        self.left_hdr = tk.Frame(top, bg=BG_PANEL)
        self.left_hdr.grid(row=0, column=0, sticky="nsew", padx=(16, 8), pady=8)
        self.left_hdr.bind("<Configure>", lambda _e: self._refresh_source_label())

        title_row = tk.Frame(self.left_hdr, bg=BG_PANEL)
        title_row.pack(anchor=tk.W, fill=tk.X)
        tk.Label(
            title_row,
            text="NR Discovery Overhaul",
            bg=BG_PANEL,
            fg=GOLD,
            font=("Microsoft YaHei UI", 13, "bold"),
        ).pack(side=tk.LEFT)
        self.lbl_conn_badge = tk.Label(
            title_row,
            text="  ○ 未连接",
            bg=BG_PANEL,
            fg=ACCENT_GRAY,
            font=("Microsoft YaHei UI", 9, "bold"),
        )
        self.lbl_conn_badge.pack(side=tk.LEFT, padx=(8, 0))

        self.source_font = tkfont.Font(family="Microsoft YaHei UI", size=9)
        self.lbl_source = tk.Label(
            self.left_hdr,
            text=self.full_source_text,
            bg=BG_PANEL,
            fg=FG_MUTED,
            anchor="w",
            font=self.source_font,
        )
        self.lbl_source.pack(anchor=tk.W, fill=tk.X)

        right_hdr = tk.Frame(top, bg=BG_PANEL)
        right_hdr.grid(row=0, column=1, sticky="e", padx=(4, 14), pady=10)
        ttk.Button(right_hdr, text="加载 regulation.bin", style="Dark.TButton", command=self._on_pick_regulation_file).pack(side=tk.LEFT, padx=3)
        ttk.Button(right_hdr, text="保存", style="Gold.TButton", command=self._on_save).pack(side=tk.LEFT, padx=(8, 0))

        # ===== Main Split Body =====
        body = tk.Frame(self, bg=BG_MAIN)
        body.pack(fill=tk.BOTH, expand=True, padx=12, pady=10)

        # Left Navigation
        nav = tk.Frame(body, bg=BG_PANEL, width=184, highlightbackground=BORDER_CLR, highlightthickness=1)
        nav.pack(side=tk.LEFT, fill=tk.Y, padx=(0, 12))
        nav.pack_propagate(False)

        self.nav_buttons: dict[str, tk.Button] = {}
        self.nav_counts: dict[str, tk.Label] = {}
        for idx, (key, title) in enumerate([
            ("dormant", "潜在能力 Buff"),
            ("weapon", "武器被动词条"),
            ("monitor", "监控与调试"),
            ("settings", "设置"),
        ]):
            card = tk.Frame(nav, bg=BG_PANEL)
            card.pack(fill=tk.X, padx=10, pady=(12 if idx == 0 else 4, 4))
            btn = tk.Button(
                card,
                text=title,
                anchor="w",
                padx=12,
                pady=10,
                bd=0,
                relief=tk.FLAT,
                cursor="hand2",
                font=("Microsoft YaHei UI", 10, "bold"),
                bg=BG_ROW,
                fg=FG_TEXT,
                activebackground=BG_ROW_SEL,
                activeforeground=GOLD,
                command=lambda k=key: self._switch_tab(k),
            )
            btn.pack(fill=tk.X)
            self.nav_buttons[key] = btn
            if key in ("dormant", "weapon"):
                cnt = tk.Label(card, text="0 / 0", bg=BG_PANEL, fg=FG_MUTED, font=("Microsoft YaHei UI", 8))
                cnt.pack(anchor=tk.W, padx=12, pady=(2, 2))
                self.nav_counts[key] = cnt

        # Right Content Container
        self.right_container = tk.Frame(body, bg=BG_MAIN)
        self.right_container.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)

        self.list_view = tk.Frame(self.right_container, bg=BG_PANEL, highlightbackground=BORDER_CLR, highlightthickness=1)
        self._build_list_view()

        self.monitor_view = tk.Frame(self.right_container, bg=BG_PANEL, highlightbackground=BORDER_CLR, highlightthickness=1)
        self._build_monitor_view()

        self.settings_view = tk.Frame(self.right_container, bg=BG_PANEL, highlightbackground=BORDER_CLR, highlightthickness=1)
        self._build_settings_view()

        # ===== Bottom Status Bar =====
        self.status_var = tk.StringVar(value="就绪")
        status_bar = tk.Label(
            self,
            textvariable=self.status_var,
            anchor="w",
            bg="#121318",
            fg=FG_MUTED,
            padx=14,
            pady=5,
            font=("Microsoft YaHei UI", 9),
        )
        status_bar.pack(fill=tk.X, side=tk.BOTTOM)

    def _refresh_source_label(self):
        avail = self.left_hdr.winfo_width() - 8
        if avail > 60:
            shown = elide_middle(self.full_source_text, self.source_font, avail)
        else:
            shown = self.full_source_text
        self.lbl_source.config(text=shown)

    def _build_list_view(self):
        # Grid toolbar: search input shrinks fluidly, buttons never clip
        toolbar = tk.Frame(self.list_view, bg=BG_PANEL)
        toolbar.pack(fill=tk.X, padx=12, pady=10)
        toolbar.grid_columnconfigure(1, weight=1, minsize=80)

        tk.Label(toolbar, text="搜索", bg=BG_PANEL, fg=FG_MUTED, font=("Microsoft YaHei UI", 9)).grid(row=0, column=0, padx=(0, 6))
        self.search_var = tk.StringVar()
        self.search_var.trace_add("write", lambda *_: self._refresh_list_view())
        ent_search = tk.Entry(
            toolbar,
            textvariable=self.search_var,
            bg=BG_INPUT,
            fg=FG_TEXT,
            insertbackground=GOLD,
            relief=tk.FLAT,
            font=("Microsoft YaHei UI", 10),
            width=12,
            highlightbackground=BORDER_CLR,
            highlightthickness=1,
        )
        ent_search.grid(row=0, column=1, sticky="ew", padx=(0, 10), ipady=4)

        self.only_selected_var = tk.BooleanVar(value=False)
        ttk.Checkbutton(
            toolbar,
            text="仅看已选",
            variable=self.only_selected_var,
            style="Dark.TCheckbutton",
            command=self._refresh_list_view,
        ).grid(row=0, column=2, padx=(0, 10))

        ttk.Button(toolbar, text="全选", style="Dark.TButton", command=self._select_all_visible).grid(row=0, column=3, padx=3)
        ttk.Button(toolbar, text="清空选择", style="Dark.TButton", command=self._clear_current_category).grid(row=0, column=4, padx=(3, 0))

        tree_wrap = tk.Frame(self.list_view, bg=BG_MAIN)
        tree_wrap.pack(fill=tk.BOTH, expand=True, padx=12, pady=(0, 12))

        self.tree = ttk.Treeview(
            tree_wrap,
            columns=("name", "vals", "info"),
            show="headings",
            selectmode="browse",
            style="Catalog.Treeview",
        )
        self.tree.heading("name", text="词条名称", anchor="w")
        self.tree.heading("vals", text="数值", anchor="w")
        self.tree.heading("info", text="说明", anchor="w")
        self.tree.column("name", width=260, minwidth=100, anchor="w", stretch=True)
        self.tree.column("vals", width=130, minwidth=70, anchor="w", stretch=True)
        self.tree.column("info", width=280, minwidth=100, anchor="w", stretch=True)

        # Pack scrollbar BEFORE tree so scrollbar is never pushed off-screen
        vsb = ttk.Scrollbar(tree_wrap, orient="vertical", command=self.tree.yview)
        self.tree.configure(yscrollcommand=vsb.set)
        vsb.pack(side=tk.RIGHT, fill=tk.Y)
        self.tree.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)

        self.tree.tag_configure("checked", background="#2A332B", foreground="#CFEFD9")
        self.tree.tag_configure("unchecked_even", background=BG_ROW, foreground=FG_TEXT)
        self.tree.tag_configure("unchecked_odd", background=BG_ROW_ALT, foreground=FG_TEXT)

        self.tree.bind("<Button-1>", self._on_tree_click)
        self.tree.bind("<space>", self._on_tree_space)
        self.tree.bind("<Configure>", self._on_tree_resize)

    def _on_tree_resize(self, event):
        w = max(280, event.width - 4)
        c1 = int(w * 0.40)
        c2 = int(w * 0.20)
        c3 = max(80, w - c1 - c2)
        self.tree.column("name", width=c1)
        self.tree.column("vals", width=c2)
        self.tree.column("info", width=c3)

    def _build_monitor_view(self):
        cards = tk.Frame(self.monitor_view, bg=BG_PANEL)
        cards.pack(fill=tk.X, padx=14, pady=(14, 8))
        for col in range(3):
            cards.grid_columnconfigure(col, weight=1, uniform="stat_card")

        # Card 1: Big Discovery Display
        c1 = tk.Frame(cards, bg=BG_CARD, highlightbackground=BORDER_CLR, highlightthickness=1)
        c1.grid(row=0, column=0, sticky="nsew", padx=(0, 8))
        tk.Label(c1, text="当前观察力", bg=BG_CARD, fg=FG_MUTED, font=("Microsoft YaHei UI", 9)).pack(anchor=tk.W, padx=12, pady=(10, 2))
        self.lbl_big_disc = tk.Label(c1, text="--", bg=BG_CARD, fg=GOLD, font=("Consolas", 26, "bold"))
        self.lbl_big_disc.pack(anchor=tk.W, padx=12)
        self.lbl_disc_source = tk.Label(c1, text="未连接", bg=BG_CARD, fg=FG_MUTED, font=("Microsoft YaHei UI", 9))
        self.lbl_disc_source.pack(anchor=tk.W, padx=12, pady=(0, 10))

        # Card 2: Party & Local Details
        c2 = tk.Frame(cards, bg=BG_CARD, highlightbackground=BORDER_CLR, highlightthickness=1)
        c2.grid(row=0, column=1, sticky="nsew", padx=(0, 8))
        tk.Label(c2, text="角色与队伍", bg=BG_CARD, fg=FG_MUTED, font=("Microsoft YaHei UI", 9)).pack(anchor=tk.W, padx=12, pady=(10, 4))
        self.lbl_local_disc = tk.Label(c2, text="本机：--", bg=BG_CARD, fg=FG_TEXT, font=("Microsoft YaHei UI", 10))
        self.lbl_local_disc.pack(anchor=tk.W, padx=12, pady=2)
        self.lbl_party_disc = tk.Label(c2, text="队伍：--", bg=BG_CARD, fg=FG_TEXT, font=("Microsoft YaHei UI", 10))
        self.lbl_party_disc.pack(anchor=tk.W, padx=12, pady=2)
        self.lbl_pid_info = tk.Label(c2, text="状态：未运行", bg=BG_CARD, fg=FG_MUTED, font=("Microsoft YaHei UI", 9))
        self.lbl_pid_info.pack(anchor=tk.W, padx=12, pady=(2, 10))

        # Card 3: Active Target Hit Rates
        c3 = tk.Frame(cards, bg=BG_CARD, highlightbackground=BORDER_CLR, highlightthickness=1)
        c3.grid(row=0, column=2, sticky="nsew")
        tk.Label(c3, text="实时增幅", bg=BG_CARD, fg=FG_MUTED, font=("Microsoft YaHei UI", 9)).pack(anchor=tk.W, padx=12, pady=(10, 4))
        self.lbl_progress = tk.Label(c3, text="进度：--", bg=BG_CARD, fg=FG_TEXT, font=("Microsoft YaHei UI", 10))
        self.lbl_progress.pack(anchor=tk.W, padx=12, pady=2)
        self.lbl_buff_hit = tk.Label(c3, text="潜在能力：--", bg=BG_CARD, fg=ACCENT_GREEN, font=("Microsoft YaHei UI", 10, "bold"))
        self.lbl_buff_hit.pack(anchor=tk.W, padx=12, pady=2)
        self.lbl_wep_hit = tk.Label(c3, text="武器词条：--", bg=BG_CARD, fg=GOLD, font=("Microsoft YaHei UI", 10, "bold"))
        self.lbl_wep_hit.pack(anchor=tk.W, padx=12, pady=(2, 10))

        # Debug Control Buttons (3 compact rows, never clip at min width)
        ctrl = tk.Frame(self.monitor_view, bg=BG_CARD, highlightbackground=BORDER_CLR, highlightthickness=1)
        ctrl.pack(fill=tk.X, padx=14, pady=6)

        row1 = tk.Frame(ctrl, bg=BG_CARD)
        row1.pack(fill=tk.X, padx=12, pady=(10, 4))
        tk.Label(row1, text="改变局内观察力", width=14, anchor="w", bg=BG_CARD, fg=FG_MUTED, font=("Microsoft YaHei UI", 9)).pack(side=tk.LEFT, padx=(0, 6))
        ttk.Button(row1, text="恢复实际数值", style="Gold.TButton", command=lambda: self._send_set_discovery(-1)).pack(side=tk.LEFT, padx=3)
        for val in (100, 175, 250, 350):
            ttk.Button(row1, text=f"{val}", style="Dark.TButton", command=lambda v=val: self._send_set_discovery(v)).pack(side=tk.LEFT, padx=3)

        row2 = tk.Frame(ctrl, bg=BG_CARD)
        row2.pack(fill=tk.X, padx=12, pady=4)
        tk.Label(row2, text="自定义数值", width=14, anchor="w", bg=BG_CARD, fg=FG_MUTED, font=("Microsoft YaHei UI", 9)).pack(side=tk.LEFT, padx=(0, 6))
        self.custom_disc_var = tk.StringVar(value="350")
        tk.Entry(
            row2,
            textvariable=self.custom_disc_var,
            width=8,
            bg=BG_INPUT,
            fg=GOLD,
            insertbackground=GOLD,
            relief=tk.FLAT,
            font=("Consolas", 10),
            highlightbackground=BORDER_CLR,
            highlightthickness=1,
        ).pack(side=tk.LEFT, ipady=3, padx=(3, 4))
        ttk.Button(row2, text="应用", style="Dark.TButton", command=self._on_apply_custom_disc).pack(side=tk.LEFT, padx=3)

        row3 = tk.Frame(ctrl, bg=BG_CARD)
        row3.pack(fill=tk.X, padx=12, pady=(4, 10))
        ttk.Button(row3, text="连接游戏", style="Gold.TButton", command=self._on_connect_game).pack(side=tk.LEFT, padx=3)
        ttk.Button(row3, text="重载配置", style="Dark.TButton", command=lambda: self._send_cmd("reload", "已重载配置")).pack(side=tk.LEFT, padx=3)
        ttk.Button(row3, text="记录快照", style="Dark.TButton", command=lambda: self._send_cmd("snapshot", "已记录快照")).pack(side=tk.LEFT, padx=3)
        ttk.Button(row3, text="打开日志", style="Dark.TButton", command=self._on_open_log).pack(side=tk.LEFT, padx=3)

        # Live Log Tail Box (pack scrollbars BEFORE Text so they never hide)
        log_hdr = tk.Frame(self.monitor_view, bg=BG_PANEL)
        log_hdr.pack(fill=tk.X, padx=14, pady=(6, 2))
        tk.Label(log_hdr, text="运行日志", bg=BG_PANEL, fg=FG_MUTED, font=("Microsoft YaHei UI", 9, "bold")).pack(side=tk.LEFT)

        log_wrap = tk.Frame(self.monitor_view, bg=BG_INPUT, highlightbackground=BORDER_CLR, highlightthickness=1)
        log_wrap.pack(fill=tk.BOTH, expand=True, padx=14, pady=(0, 12))
        self.txt_log = tk.Text(
            log_wrap,
            bg=BG_INPUT,
            fg="#CFCBC2",
            insertbackground=GOLD,
            relief=tk.FLAT,
            font=("Consolas", 9),
            wrap=tk.NONE,
            state=tk.DISABLED,
        )
        log_vsb = ttk.Scrollbar(log_wrap, orient="vertical", command=self.txt_log.yview)
        log_hsb = ttk.Scrollbar(log_wrap, orient="horizontal", command=self.txt_log.xview)
        self.txt_log.configure(yscrollcommand=log_vsb.set, xscrollcommand=log_hsb.set)
        log_vsb.pack(side=tk.RIGHT, fill=tk.Y)
        log_hsb.pack(side=tk.BOTTOM, fill=tk.X)
        self.txt_log.pack(side=tk.LEFT, fill=tk.BOTH, expand=True, padx=6, pady=6)

    def _build_settings_view(self):
        # Pack scrollbar BEFORE canvas so it never hides on narrow windows
        self.settings_canvas = tk.Canvas(self.settings_view, bg=BG_PANEL, highlightthickness=0)
        vsb = ttk.Scrollbar(self.settings_view, orient="vertical", command=self.settings_canvas.yview)
        self.settings_inner = tk.Frame(self.settings_canvas, bg=BG_PANEL)
        self._settings_win_id = self.settings_canvas.create_window((0, 0), window=self.settings_inner, anchor="nw")
        self.settings_canvas.configure(yscrollcommand=vsb.set)

        vsb.pack(side=tk.RIGHT, fill=tk.Y)
        self.settings_canvas.pack(side=tk.LEFT, fill=tk.BOTH, expand=True, padx=(10, 4), pady=10)

        self.settings_inner.bind("<Configure>", lambda _e: self.settings_canvas.configure(scrollregion=self.settings_canvas.bbox("all")))
        self.settings_canvas.bind("<Configure>", self._on_settings_canvas_configure)

        self.setting_vars: dict[tuple[str, str], tk.Variable] = {}
        self._setting_wrap_labels: list[tk.Label] = []
        inner = self.settings_inner

        def add_section(title: str, first: bool = False):
            tk.Label(
                inner,
                text=title,
                bg=BG_PANEL,
                fg=GOLD,
                font=("Microsoft YaHei UI", 11, "bold"),
            ).pack(anchor=tk.W, padx=14, pady=(6 if first else 18, 4))
            tk.Frame(inner, bg=BORDER_CLR, height=1).pack(fill=tk.X, padx=14, pady=(0, 8))

        def add_bool(sec: str, key: str, label: str, hint: str = ""):
            box = tk.Frame(inner, bg=BG_PANEL)
            box.pack(fill=tk.X, padx=18, pady=(5, 4))
            var = tk.BooleanVar(value=bool(self.cfg[sec][key]))
            self.setting_vars[(sec, key)] = var
            ttk.Checkbutton(box, text=label, variable=var, style="Dark.TCheckbutton").pack(anchor=tk.W)
            if hint:
                lbl_h = tk.Label(box, text=hint, anchor="w", justify=tk.LEFT, bg=BG_PANEL, fg=FG_MUTED, font=("Microsoft YaHei UI", 8))
                lbl_h.pack(anchor=tk.W, padx=(22, 0), pady=(1, 0))
                self._hint_labels.append(lbl_h)

        def add_choice(sec: str, key: str, label: str, options: list[str], initial: str, hint: str = ""):
            row = tk.Frame(inner, bg=BG_PANEL)
            row.pack(fill=tk.X, padx=18, pady=(6, 5))
            row.grid_columnconfigure(0, weight=1)
            row.grid_columnconfigure(1, weight=0)
            lbl_t = tk.Label(row, text=label, anchor="w", justify=tk.LEFT, bg=BG_PANEL, fg=FG_TEXT, font=("Microsoft YaHei UI", 9))
            lbl_t.grid(row=0, column=0, sticky="w", padx=(0, 12))
            self._setting_wrap_labels.append(lbl_t)
            var = tk.StringVar(value=initial)
            self.setting_vars[(sec, key)] = var
            cb = ttk.Combobox(
                row,
                textvariable=var,
                values=options,
                state="readonly",
                width=12,
                style="Dark.TCombobox",
                font=("Microsoft YaHei UI", 9),
            )
            cb.grid(row=0, column=1, sticky="e")
            # Prevent mousewheel over closed combobox from accidentally changing value
            cb.bind("<MouseWheel>", self._on_combobox_wheel)
            if hint:
                lbl_h = tk.Label(row, text=hint, anchor="w", justify=tk.LEFT, bg=BG_PANEL, fg=FG_MUTED, font=("Microsoft YaHei UI", 8))
                lbl_h.grid(row=1, column=0, columnspan=2, sticky="ew", pady=(2, 0))
                self._hint_labels.append(lbl_h)

        def add_num(sec: str, key: str, label: str, hint: str = ""):
            row = tk.Frame(inner, bg=BG_PANEL)
            row.pack(fill=tk.X, padx=18, pady=(6, 5))
            row.grid_columnconfigure(0, weight=1)
            row.grid_columnconfigure(1, weight=0)
            lbl_t = tk.Label(row, text=label, anchor="w", justify=tk.LEFT, bg=BG_PANEL, fg=FG_TEXT, font=("Microsoft YaHei UI", 9))
            lbl_t.grid(row=0, column=0, sticky="w", padx=(0, 12))
            self._setting_wrap_labels.append(lbl_t)
            var = tk.StringVar(value=str(self.cfg[sec][key]))
            self.setting_vars[(sec, key)] = var
            tk.Entry(
                row,
                textvariable=var,
                width=11,
                justify="right",
                bg=BG_INPUT,
                fg=GOLD,
                insertbackground=GOLD,
                relief=tk.FLAT,
                font=("Consolas", 10),
                highlightbackground=BORDER_CLR,
                highlightthickness=1,
            ).grid(row=0, column=1, sticky="e", ipady=3)
            if hint:
                lbl_h = tk.Label(row, text=hint, anchor="w", justify=tk.LEFT, bg=BG_PANEL, fg=FG_MUTED, font=("Microsoft YaHei UI", 8))
                lbl_h.grid(row=1, column=0, columnspan=2, sticky="ew", pady=(2, 0))
                self._hint_labels.append(lbl_h)

        # Section 1: 曲线配置
        add_section("曲线配置", first=True)
        party_init = PARTY_MODE_MAX if self.cfg["general"]["team_max_discovery"] else PARTY_MODE_SELF
        add_choice("general", "team_max_discovery", "联机时采用谁的观察力", [PARTY_MODE_MAX, PARTY_MODE_SELF], party_init)
        add_num("general", "cap_discovery", "达到最高加成的观察力上限", "默认 350；观察力达到此值时，下方各项概率取满")
        add_num("general", "curve_exponent", "观察力收益的边际递减曲线指数", "默认 0.5（前中期提升快、后期平缓）；设为 1.0 为匀速线性增长")

        # Section 2: 潜在能力 Buff
        add_section("潜在能力 Buff")
        add_bool("dormant_power", "enabled", "启用mod影响")
        add_num("dormant_power", "max_target_hit_chance", "满观察力时，已选 Buff 的出现概率", "范围 0~1；设为 1.0 时满观察力 100% 出现已选 Buff")
        add_bool(
            "dormant_power",
            "enable_pool_upgrade",
            "允许低档 Buff 升级为同名高数值版本",
            "仅对存在更高数值档位的同名 Buff 生效，例如 +10% 升为 +15%",
        )
        add_num("dormant_power", "max_blue_to_purple_pool_chance", "满观察力时，低档同名 Buff 的升级概率", "范围 0~1，默认 0.85")
        add_num("dormant_power", "upgrade_target_table_id", "同名高数值 Buff 的优先查找池 ID", "默认 4200300，找不到时自动扫描其他活跃池")
        add_bool("dormant_power", "cross_pool_whitelist_redirect", "当前球不含已选 Buff 时，自动切换到包含已选 Buff 的池子")
        add_num("dormant_power", "max_cross_pool_redirect_chance", "满观察力时，自动切换 Buff 池的概率", "范围 0~1，默认 1.0")

        # Section 3: 武器被动词条
        add_section("武器被动词条")
        add_bool("weapon_passive", "enabled", "启用mod影响")
        add_bool("weapon_passive", "allow_cross_rarity", "允许低品质武器抽到更高品质的被动词条")
        add_num("weapon_passive", "max_tier1_to_tier2_chance", "满观察力时，低档词条 T1 升为中档 T2 的概率", "范围 0~1，默认 0.85；低中观察力阶段主要触发此项")
        add_num("weapon_passive", "tier3_jump_threshold", "允许低档词条 T1 直接跳升为高档 T3 的观察力门槛", "默认 300；观察力低于此值时不会触发 T1 直升 T3")
        add_num("weapon_passive", "max_tier1_to_tier3_chance", "满观察力时，低档词条 T1 直升为高档 T3 的概率", "范围 0~1，默认 0.85；观察力超过门槛后快速提升至此值")
        add_num("weapon_passive", "max_tier2_to_tier3_chance", "满观察力时，中档词条 T2 升为高档 T3 的概率", "范围 0~1，默认 1.0")
        add_bool("weapon_passive", "enable_effect_weighting", "提高武器被动词条池内已选词条的出现概率")
        add_num("weapon_passive", "max_effect_hit_chance", "满观察力时，武器出现已选被动词条的概率", "范围 0~1；设为 1.0 时满观察力 100% 出现已选词条，自动跳过诅咒池")

        # Section 4: 日志
        add_section("日志")
        add_bool("debug", "enabled", "生成运行日志文件（nr_discovery_overhaul.log）")
        add_bool("debug", "verbose_log", "在日志中记录每次抽球与武器生成的详细过程")
        tk.Frame(inner, bg=BG_PANEL, height=18).pack(fill=tk.X)

    def _on_settings_canvas_configure(self, event):
        self.settings_canvas.itemconfigure(self._settings_win_id, width=event.width)
        title_wrap = max(180, event.width - 155)
        for lbl in self._setting_wrap_labels:
            lbl.configure(wraplength=title_wrap)
        hint_wrap = max(200, event.width - 56)
        for lbl in self._hint_labels:
            lbl.configure(wraplength=hint_wrap)

    def _is_descendant(self, widget, ancestor) -> bool:
        cur = widget
        while cur is not None:
            if cur == ancestor:
                return True
            cur = getattr(cur, "master", None)
        return False

    def _scroll_settings_canvas(self, delta: int):
        y0, y1 = self.settings_canvas.yview()
        if y0 <= 0.0 and y1 >= 1.0:
            return
        steps = -1 * int(delta / 120) if abs(delta) >= 120 else (-1 if delta > 0 else 1)
        self.settings_canvas.yview_scroll(steps * 2, "units")

    def _on_combobox_wheel(self, event):
        if self.current_tab == "settings":
            self._scroll_settings_canvas(event.delta)
        return "break"

    def _on_global_mousewheel(self, event):
        if self.current_tab != "settings":
            return
        w = self.winfo_containing(event.x_root, event.y_root)
        if w is None:
            return
        if "popdown" in str(w).lower():
            return
        if self._is_descendant(w, self.settings_view):
            self._scroll_settings_canvas(event.delta)

    # ===== Live Telemetry & Debug Commands =====
    def _request_rebind_silent(self):
        try:
            register_active_data_dir()
            send_dll_command(f"rebind={APP_DIR}")
            self._last_rebind_ts = time.monotonic()
        except Exception:
            pass

    def _on_connect_game(self):
        self.status_var.set("正在连接游戏...")
        self._request_rebind_silent()
        self.after(600, self._verify_connect_result)

    def _verify_connect_result(self):
        alive, data = read_live_telemetry()
        if alive and data:
            pid = data.get("pid", "?")
            self.status_var.set(f"已连接游戏 (PID {pid})")
        else:
            self.status_var.set("未检测到运行中的插件，请确认游戏已启动并加载 nr_discovery_overhaul.dll")

    def _send_cmd(self, cmd_line: str, ok_msg: str):
        try:
            send_dll_command(cmd_line)
            self.status_var.set(ok_msg)
        except Exception as exc:
            messagebox.showerror("失败", str(exc))

    def _send_set_discovery(self, val: float):
        if val < 0:
            self._send_cmd("set_discovery=-1", "已恢复真实观察力")
        else:
            self._send_cmd(f"set_discovery={val:.1f}", f"观察力已覆盖为 {val:.1f}")

    def _on_apply_custom_disc(self):
        try:
            v = float(self.custom_disc_var.get().strip())
        except ValueError:
            messagebox.showerror("输入无效", "请输入有效数字（-1 恢复真实值）")
            return
        self._send_set_discovery(v)

    def _on_open_log(self):
        if not os.path.isfile(LOG_FILE_PATH):
            messagebox.showinfo("提示", "尚未生成日志文件")
            return
        try:
            os.startfile(LOG_FILE_PATH)
        except Exception as exc:
            messagebox.showerror("打开失败", str(exc))

    def _get_toml_sig(self) -> tuple[int, int] | None:
        try:
            st = os.stat(TOML_PATH)
            return (st.st_mtime_ns, st.st_size)
        except OSError:
            return None

    def _check_external_toml_sync(self):
        sig = self._get_toml_sig()
        if sig is None or sig == self._last_toml_sig:
            return
        try:
            latest = load_toml(TOML_PATH)
        except Exception:
            return
        self._last_toml_sig = sig
        self.cfg["dormant_power"]["whitelist_buff_ids"] = latest["dormant_power"]["whitelist_buff_ids"]
        if latest["dormant_power"].get("same_name_tier_pairs"):
            self.cfg["dormant_power"]["same_name_tier_pairs"] = latest["dormant_power"]["same_name_tier_pairs"]
        self.cfg["weapon_passive"]["whitelist_effect_ids"] = latest["weapon_passive"]["whitelist_effect_ids"]
        if self.catalog_loaded:
            self._sync_selection_from_cfg()
            self._update_nav_counts()
            self._refresh_list_view()
        if hasattr(self, "status_var"):
            self.status_var.set("已自动同步局内词条选择")

    def _poll_live_telemetry(self):
        self._check_external_toml_sync()
        alive, data = read_live_telemetry()
        if alive and data:
            dll_dir = str(data.get("data_dir", "") or "").strip()
            if dll_dir:
                try:
                    same = os.path.normcase(os.path.abspath(dll_dir)) == os.path.normcase(os.path.abspath(APP_DIR))
                except Exception:
                    same = True
                if not same and (time.monotonic() - self._last_rebind_ts) >= 2.0:
                    self._request_rebind_silent()

            eff = float(data.get("effective_discovery", 100.0))
            loc = float(data.get("local_discovery", 100.0))
            is_ovr = bool(data.get("is_override", False))
            party_vals = data.get("party_values", [])
            party_n = int(data.get("party_players", len(party_vals)))
            prog = float(data.get("progress", 0.0))
            b_hit = float(data.get("buff_hit_pct", 0.0))
            w_hit = float(data.get("weapon_hit_pct", 0.0))
            pid = data.get("pid", "?")
            hooks_ok = bool(data.get("hooks_ready", False))

            self.lbl_conn_badge.config(
                text=f"  ● 已连接",
                fg=ACCENT_GREEN if hooks_ok else ACCENT_ORANGE,
            )
            self.lbl_big_disc.config(text=f"{eff:.1f}", fg=ACCENT_ORANGE if is_ovr else GOLD)
            self.lbl_disc_source.config(
                text="调试覆盖" if is_ovr else "实时数值",
                fg=ACCENT_ORANGE if is_ovr else ACCENT_GREEN,
            )
            self.lbl_local_disc.config(text=f"本机：{loc:.1f}")
            if party_vals:
                pv_str = ", ".join(f"{float(x):.0f}" for x in party_vals)
                self.lbl_party_disc.config(text=f"队伍：{party_n} 人 [{pv_str}]")
            else:
                self.lbl_party_disc.config(text=f"队伍：{party_n} 人")
            self.lbl_pid_info.config(
                text=f"PID {pid} · {'正常' if hooks_ok else '初始化中'}",
                fg=ACCENT_GREEN if hooks_ok else ACCENT_ORANGE,
            )
            self.lbl_progress.config(text=f"进度：{prog * 100.0:.1f}%")
            self.lbl_buff_hit.config(text=f"潜在能力：{b_hit:.1f}%")
            self.lbl_wep_hit.config(text=f"武器词条：{w_hit:.1f}%")
        else:
            self.lbl_conn_badge.config(text="  ○ 未连接", fg=ACCENT_GRAY)
            self.lbl_big_disc.config(text="--", fg=ACCENT_GRAY)
            self.lbl_disc_source.config(text="未连接", fg=FG_MUTED)
            self.lbl_local_disc.config(text="本机：--")
            self.lbl_party_disc.config(text="队伍：--")
            self.lbl_pid_info.config(text="状态：未运行", fg=ACCENT_GRAY)
            self.lbl_progress.config(text="进度：--")
            self.lbl_buff_hit.config(text="潜在能力：--")
            self.lbl_wep_hit.config(text="武器词条：--")

        if self.current_tab == "monitor":
            tail = read_log_tail(35)
            if tail != self._last_log_snapshot:
                self._last_log_snapshot = tail
                self.txt_log.config(state=tk.NORMAL)
                self.txt_log.delete("1.0", tk.END)
                self.txt_log.insert(tk.END, tail)
                self.txt_log.see(tk.END)
                self.txt_log.config(state=tk.DISABLED)

        self._poll_job = self.after(500, self._poll_live_telemetry)

    # ===== Catalog & Selection Logic =====
    def _sync_selection_from_cfg(self):
        wl_buff = set(self.cfg["dormant_power"]["whitelist_buff_ids"])
        wl_wep = set(self.cfg["weapon_passive"]["whitelist_effect_ids"])
        self.selected_buff_names = {
            g.group_name for g in self.buff_groups if any(i in wl_buff for i in g.ids)
        }
        self.selected_weapon_names = {
            g.group_name for g in self.weapon_groups if any(i in wl_wep for i in g.ids)
        }

    def _load_initial_catalog(self):
        last_reg = self.ui_state.get("last_regulation_file")
        if last_reg and os.path.isfile(last_reg):
            try:
                self._apply_regulation_catalog(last_reg, silent=True, clear_selection=False)
                self._switch_tab("dormant")
                return
            except Exception:
                pass
        last_dir = self.ui_state.get("last_mod_dir")
        if last_dir and os.path.isdir(last_dir):
            try:
                self._apply_regulation_catalog(last_dir, silent=True, clear_selection=False)
                self._switch_tab("dormant")
                return
            except Exception:
                pass
        self.buff_groups = []
        self.weapon_groups = []
        self.selected_buff_names.clear()
        self.selected_weapon_names.clear()
        self.catalog_loaded = False
        self.loaded_reg_path = ""
        self.full_source_text = "当前词条库：未加载"
        self._refresh_source_label()
        self._update_nav_counts()
        self._switch_tab("dormant")
        self.status_var.set("请先点击右上角「加载 regulation.bin」读取词条库")

    def _apply_regulation_catalog(self, target_path: str, silent: bool = False, clear_selection: bool = False):
        if os.path.isfile(target_path):
            self.buff_groups, self.weapon_groups, meta = load_catalog_from_regulation_file(
                target_path, VANILLA_JSON, oodle_hint_dir=APP_DIR
            )
        else:
            self.buff_groups, self.weapon_groups, meta = load_catalog_from_directory(
                target_path, VANILLA_JSON, oodle_hint_dir=APP_DIR
            )
        reg_file = meta["regulation_path"]
        self.catalog_loaded = True
        self.loaded_reg_path = reg_file
        if clear_selection:
            self.selected_buff_names.clear()
            self.selected_weapon_names.clear()
        else:
            self._sync_selection_from_cfg()
        self.full_source_text = f"当前词条库：{reg_file}"
        self._refresh_source_label()
        self.ui_state["last_regulation_file"] = reg_file
        self.ui_state.pop("last_mod_dir", None)
        save_ui_state(self.ui_state)
        self._update_nav_counts()
        self._refresh_list_view()
        self.status_var.set(f"已加载：{reg_file}")
        if not silent:
            messagebox.showinfo(
                "加载成功",
                f"潜在能力：{len(self.buff_groups)} 项\n武器词条：{len(self.weapon_groups)} 项",
            )

    def _on_pick_regulation_file(self):
        last_reg = self.ui_state.get("last_regulation_file")
        init_dir = os.path.dirname(last_reg) if (last_reg and os.path.isfile(last_reg)) else APP_DIR
        file_path = filedialog.askopenfilename(
            title="选择 regulation.bin",
            initialdir=init_dir,
            filetypes=[
                ("regulation.bin", "regulation.bin"),
                ("BIN 文件", "*.bin"),
                ("所有文件", "*.*"),
            ],
        )
        if not file_path:
            return
        try:
            self.status_var.set("正在解析 regulation.bin...")
            self.update_idletasks()
            same_file = bool(
                self.loaded_reg_path
                and os.path.normcase(os.path.abspath(file_path)) == os.path.normcase(os.path.abspath(self.loaded_reg_path))
            )
            self._apply_regulation_catalog(file_path, silent=False, clear_selection=(not same_file))
        except Exception as exc:
            self.status_var.set(f"加载失败：{exc}")
            messagebox.showerror("加载失败", str(exc))

    def _switch_tab(self, tab: str):
        self.current_tab = tab
        for k, btn in self.nav_buttons.items():
            if k == tab:
                btn.configure(bg=BG_ROW_SEL, fg=GOLD)
            else:
                btn.configure(bg=BG_ROW, fg=FG_TEXT)

        self.list_view.pack_forget()
        self.monitor_view.pack_forget()
        self.settings_view.pack_forget()
        if tab == "settings":
            self.settings_view.pack(fill=tk.BOTH, expand=True)
        elif tab == "monitor":
            self.monitor_view.pack(fill=tk.BOTH, expand=True)
            self._last_log_snapshot = ""
            tail = read_log_tail(35)
            self.txt_log.config(state=tk.NORMAL)
            self.txt_log.delete("1.0", tk.END)
            self.txt_log.insert(tk.END, tail)
            self.txt_log.see(tk.END)
            self.txt_log.config(state=tk.DISABLED)
        else:
            self.list_view.pack(fill=tk.BOTH, expand=True)
            self._refresh_list_view()

    def _current_groups_and_selected(self) -> tuple[list[MergedGroup], set[str]]:
        if self.current_tab == "weapon":
            return self.weapon_groups, self.selected_weapon_names
        return self.buff_groups, self.selected_buff_names

    def _update_nav_counts(self):
        self.nav_counts["dormant"].config(
            text=f"{len(self.selected_buff_names)} / {len(self.buff_groups)}"
        )
        self.nav_counts["weapon"].config(
            text=f"{len(self.selected_weapon_names)} / {len(self.weapon_groups)}"
        )

    def _refresh_list_view(self):
        if self.current_tab not in ("dormant", "weapon"):
            return
        groups, selected = self._current_groups_and_selected()
        kw = self.search_var.get().strip().lower()
        only_sel = self.only_selected_var.get()

        self.tree.delete(*self.tree.get_children())
        self.filtered_groups = []
        for g in groups:
            is_sel = g.group_name in selected
            if only_sel and not is_sel:
                continue
            if kw:
                hay = f"{g.group_name} {g.info} {' '.join(str(x) for x in g.ids)}".lower()
                if kw not in hay:
                    continue
            self.filtered_groups.append(g)
            prefix = "☑  " if is_sel else "☐  "
            tag = "checked" if is_sel else ("unchecked_even" if len(self.filtered_groups) % 2 == 0 else "unchecked_odd")
            val_text = g.highest_value_summary() if self.current_tab == "dormant" else g.summary_values
            self.tree.insert(
                "",
                tk.END,
                iid=str(len(self.filtered_groups) - 1),
                values=(prefix + g.group_name, val_text, g.info),
                tags=(tag,),
            )

    def _toggle_row_index(self, row_idx: int):
        if row_idx < 0 or row_idx >= len(self.filtered_groups):
            return
        g = self.filtered_groups[row_idx]
        _, selected = self._current_groups_and_selected()
        if g.group_name in selected:
            selected.remove(g.group_name)
            is_sel = False
        else:
            selected.add(g.group_name)
            is_sel = True

        prefix = "☑  " if is_sel else "☐  "
        tag = "checked" if is_sel else ("unchecked_even" if (row_idx + 1) % 2 == 0 else "unchecked_odd")
        val_text = g.highest_value_summary() if self.current_tab == "dormant" else g.summary_values
        self.tree.item(str(row_idx), values=(prefix + g.group_name, val_text, g.info), tags=(tag,))
        self._update_nav_counts()

    def _on_tree_click(self, event):
        if self.tree.identify_region(event.x, event.y) != "cell":
            return
        iid = self.tree.identify_row(event.y)
        if not iid:
            return
        self._toggle_row_index(int(iid))

    def _on_tree_space(self, _event):
        sel = self.tree.selection()
        if sel:
            self._toggle_row_index(int(sel[0]))

    def _select_all_visible(self):
        _, selected = self._current_groups_and_selected()
        for g in self.filtered_groups:
            selected.add(g.group_name)
        self._update_nav_counts()
        self._refresh_list_view()

    def _clear_current_category(self):
        _, selected = self._current_groups_and_selected()
        selected.clear()
        self._update_nav_counts()
        self._refresh_list_view()

    def _collect_settings_into_cfg(self) -> bool:
        self.cfg["general"]["enabled"] = True
        self.cfg["general"]["auto_reload_config"] = True
        self.cfg["general"]["base_discovery"] = 100.0
        self.cfg["weapon_passive"]["allow_extended_tiers"] = True
        self.cfg["weapon_passive"]["max_extended_tier_chance"] = 1.00
        self.cfg["debug"]["enable_hotkeys"] = False

        for (sec, key), var in self.setting_vars.items():
            if (sec, key) == ("general", "team_max_discovery"):
                self.cfg[sec][key] = (str(var.get()).strip() == PARTY_MODE_MAX)
                continue
            cur = self.cfg[sec][key]
            if isinstance(cur, bool):
                self.cfg[sec][key] = bool(var.get())
            elif isinstance(cur, int):
                try:
                    self.cfg[sec][key] = int(str(var.get()).strip())
                except ValueError:
                    messagebox.showerror("参数格式错误", f"[{sec}] {key} 必须为整数")
                    return False
            elif isinstance(cur, float):
                try:
                    self.cfg[sec][key] = float(str(var.get()).strip())
                except ValueError:
                    messagebox.showerror("参数格式错误", f"[{sec}] {key} 必须为数字")
                    return False

        if self.catalog_loaded:
            known_buff_ids = {i for g in self.buff_groups for i in g.ids}
            known_wep_ids = {i for g in self.weapon_groups for i in g.ids}
            extra_buff_ids = [
                i for i in self.cfg["dormant_power"].get("whitelist_buff_ids", []) if i not in known_buff_ids
            ]
            extra_wep_ids = [
                i for i in self.cfg["weapon_passive"].get("whitelist_effect_ids", []) if i not in known_wep_ids
            ]

            buff_ids: list[int] = list(extra_buff_ids)
            for g in self.buff_groups:
                if g.group_name in self.selected_buff_names:
                    buff_ids.extend(g.highest_value_ids())

            wep_ids: list[int] = list(extra_wep_ids)
            for g in self.weapon_groups:
                if g.group_name in self.selected_weapon_names:
                    wep_ids.extend(g.ids)

            self.cfg["dormant_power"]["whitelist_buff_ids"] = sorted(set(buff_ids))
            self.cfg["dormant_power"]["same_name_tier_pairs"] = build_lower_to_higher_pairs(self.buff_groups)
            self.cfg["weapon_passive"]["whitelist_effect_ids"] = sorted(set(wep_ids))
        return True

    def _on_save(self):
        if not self._collect_settings_into_cfg():
            return
        try:
            register_active_data_dir()
            save_toml(TOML_PATH, self.cfg)
            self._last_toml_sig = self._get_toml_sig()
            self.status_var.set("已保存，局内约 1 秒自动生效")
            messagebox.showinfo(
                "已保存",
                f"潜在能力：{len(self.selected_buff_names)} 项\n武器词条：{len(self.selected_weapon_names)} 项\n\n局内约 1 秒自动生效。",
            )
        except Exception as exc:
            messagebox.showerror("保存失败", str(exc))

    def destroy(self):
        if self._poll_job is not None:
            try:
                self.after_cancel(self._poll_job)
            except Exception:
                pass
        super().destroy()


def main():
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    except Exception:
        pass
    app = ConfiguratorApp()
    app.mainloop()


if __name__ == "__main__":
    main()
