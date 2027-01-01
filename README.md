# NR Discovery Overhaul

《艾尔登法环：黑夜君临》观察力联动插件与配置器，将角色观察力与潜在能力 Buff、武器被动词条的出现概率及品质档位挂钩。

> [!CAUTION]
> 仅限离线模式及 Seamless Co-op 无缝联机使用，严禁用于官方联机或绕过反作弊。

---

## 说明


### 观察力收益曲线
记生效观察力为 $d$，原版基线为 $d_{\text{base}} = 100$，观察力上限为 $d_{\text{cap}}$，曲线指数为 $\gamma$。

- $d \le d_{\text{base}}$ 时：曲线进度 $t(d) = 0$，各项概率为原版情况。
- $d > d_{\text{base}}$ 时：

$$t(d) = \left(\mathrm{clamp}\left(\frac{d - d_{\text{base}}}{d_{\text{cap}} - d_{\text{base}}},\ 0,\ 1\right)\right)^{\gamma}$$

  默认 $d_{\text{cap}} = 350$ ， $\gamma = 0.5$ ，可在配置器中自定义。
- **目标命中率** $p_{\text{target}}$ 在原版基础命中率 $p_0 = \frac{W_{\text{wl}}}{W_{\text{wl}} + W_{\text{other}}}$ 与设定上限 $p_{\max}$ 之间按 $t(d)$ 线性插值：

$$p_{\text{target}} = p_0 + t(d) \cdot \left(p_{\max} - p_0\right)$$

  其中 $W_{\text{wl}}$ 为当前池内已选词条的原版权重之和， $W_{\text{other}}$ 为当前池内其余有效词条的原版权重之和。

  当 $p_{\text{target}}$ 达到 `1.0` 时，直接将非白名单权重归零实现必中。不过对武器被动词条而言，如果当前池里可用的已选词条少于 3 条，则不将其余词条归零，而是改为约 `99.9%` 的高权重，以免一把武器同时抽多个词条槽时因防重复规则无词条可选。
- **潜在能力 Buff 总命中率**：开启自动跨池切换后，设跨池切换上限为 $p_{\text{redir,max}}$ 、切换概率为 $p_{\text{redir}} = t(d) \cdot p_{\text{redir,max}}$ ，实际命中率为：

$$P_{\text{hit}} = P_{\text{in}} \cdot p_{\text{target}} + (1 - P_{\text{in}}) \cdot p_{\text{redir}} \cdot p_{\text{target}}$$

  其中 $P_{\text{in}}$ 为原球池本身包含至少一条已选 Buff 的概率。
- 多人联机时可在配置器中切换取全队最高或仅本人观察力作为 $d$ 。

### 潜在能力 Buff
- **池内目标爆率**：按当前池的真实行数与总权重反算权重，不受池子规模稀释；满观察力设为 `1.0` 时 100% 必中已选 Buff，全拥有时自动回退，避免出空球。
- **只保留最高数值**：同名多档 Buff 在白名单中自动只取最高数值，并在同一个球与混合池中屏蔽低数值变体。
- **同名词条升级**：仅对存在更高数值版本的同名 Buff 按概率升级，不影响独特机制 Buff。
- **自动跨池切换**：当前球池不含已选 Buff 时，按概率切换至包含目标 Buff 的其他活跃池。

### 武器被动词条
- **分阶段跨品质升档**：中低观察力阶段主要触发 T1 升 T2；观察力超过自定义门槛后开始触发 T1 直升 T3，默认门槛为 `300`。
- **池内目标爆率**：按真实权重反算目标命中率。

### 局内交互界面（「观测」）
- 在圆桌厅堂与**仪式台**交互时新增 **「观测」** 选项，可直接打开局内词条与潜在能力配置界面。
- 直接从游戏内存读取当前生效的词条与文本数据，支持实时搜索、已选筛选、悬停查看完整说明，勾选后立即生效并同步写入 `nr_discovery_overhaul.toml`。
- 支持键鼠与手柄操作（`Z`/`C` 或 `LB`/`RB` 切换标签，`X` 仅看已选，`F` 全选，`Del`/`Y` 清空，`Q`/`Esc`/`B` 返回）。

P.S.  游戏每次生成潜在能力里的 Buff 或武器被动词条时，都会从一张对应的候选列表中按权重随机抽取一条，这样的列表我称为**词条池**。上文的**当前池**，指游戏正在抽取的词条池。

---

## 使用方式

从 GitHub **Releases** 下载最新发行包并解压至英文路径。

1. 通过 Mod Engine 3 加载同目录的 `nr_discovery_overhaul.me3`：
   ```powershell
   me3 launch -g nightreign -p nr_discovery_overhaul.me3 --disable-arxan true
   ```
   若使用其他原生 DLL 加载器，直接导入 `nr_discovery_overhaul.dll` 即可。
2. **局内选择词条与 Buff**：进入圆桌厅堂与**仪式台**交互，选择 **「观测」** 即可勾选武器词条与潜在能力，勾选后实时生效并自动保存。
3. **高级数值参数调整（可选）**：如需修改观察力上限、曲线指数、升档门槛等参数，可运行 `NR_Discovery_Configurator.exe`，点击右上角 **加载 regulation.bin** 后调整并点击 **保存**。

如需停用，移除 `nr_discovery_overhaul.dll` 即可。

---

## 从源码构建

### 构建 `nr_discovery_overhaul.dll`
依赖 [Zig 0.13.0+](https://ziglang.org/) 与 [MinHook](https://github.com/TsudaKageyu/minhook)。将 MinHook 源码克隆至 `refs/minhook/` 后执行：
```powershell
powershell -ExecutionPolicy Bypass -File .\tools\build_dll.ps1
```

### 构建 `NR_Discovery_Configurator.exe`
依赖 Python 3.11+、`cryptography`、`zstandard`、`pyinstaller`，执行：
```powershell
powershell -ExecutionPolicy Bypass -File .\tools\build_configurator_exe.ps1
```

---

## 开源许可

本项目采用 [MIT License](LICENSE) 开源，第三方组件许可见 [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)。
