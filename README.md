# LBTD&HRT Shield COMP Patch

Door Kickers 2 的 dk2ml 原生插件，把 **Light Blind - Tactical Dazzle（LBTD）** 的战术灯、爆闪、光锥、护眼致盲与闪光弹式眩晕接到盾牌上。

它不改写 LBTD，也不复制一整套灯光/致盲实现：补丁只把 LBTD 自己 `Lights_Show` 使用的发光位置改到盾牌的 `shield_light` 挂点，其余仍由 LBTD 计算。1.1.0 起还会自动识别装备 XML 中使用 `attachSlot="shield_light"` 的盾牌，并提供一个游戏内位置调整面板。

## 前置条件

- Door Kickers 2 1.16（游戏版本 116）和 dk2ml（Modloader API 3 或更高）。
- 已启用 **Light Blind - Tactical Dazzle**（Workshop 3865620245）。本补丁依赖它的 `dk2_lightblind.dll`，不依赖它的具体版本号。
- 默认示例绑定使用 **FBI HRT** 的盾牌模板。任何已安装模组的装备 XML 只要在盾牌内使用 `attachSlot="shield_light"`，都会被自动识别，不要求是 HRT。
- 不要同时启用 era's Lights and Lasers；这是 LBTD 本身的限制。

## 安装

1. 把本目录复制到 `<DoorKickers2>\mods_upload\LBTD&HRT Shield COMP Patch`。
2. 在游戏的 **Mods** 菜单中启用 **LBTD&HRT Shield COMP Patch**。
3. **完全退出游戏并重新启动**（dk2ml 菜单里的重启选项不会加载新的 DLL 模组）。

如果之前订阅过旧版，游戏实际读取的是 `steamapps\workshop\content\1239080\<编号>` 下的副本。发布新版本后请确保该副本由 Workshop 更新到新版。

## 工作方式

装备了已绑定盾牌时，补丁在游戏运行时找到 LBTD 的 `Lights_Show`，把它的灯光原点替换为：

```text
Human_Client::GetHelperNodeForEqp(SupportGearX, "shield_light")
```

返回的盾牌挂点世界坐标。helper 节点的 `matGlobal` 是角色模型空间中的矩阵，补丁按游戏自己的枪口查询方式，用角色的 `m_origin / m_left / m_up / m_forward / m_scale` 再合成一次世界坐标。然后在挂点坐标上叠加按盾牌分别设置的三轴修正（默认 `0,0,0`）。

发光方向仍是 LBTD 当帧计算出的瞄准方向，因此颜色、亮度、光锥、闪烁/爆闪、交战自动开灯、开关音效、护眼判定、距离衰减、多灯叠加、喊叫、投降和眩晕全部沿用 LBTD 本体及你在 LBTD 设置面板里的参数。

### 坐标基准与 LBTD 的枪灯偏移

LBTD 的枪灯并不是直接放在枪模型的 0,0,0 点上。它的全局枪灯默认位置是在枪焰/光束基准点后 4.0 cm、上 1.0 cm、右 3.5 cm（可在 LBTD 设置中改），而不是 0,0,0。这是为了配合枪口与枪灯的实际位置关系。

本补丁处理的是盾牌专用的 `shield_light` 节点。这个节点本身已经是灯位，因此默认修正为 `0,0,0`，即精确落在 helper 点上；不会自动叠加 LBTD 的枪械默认偏移。若某个盾牌模型的灯位需要微调，可在游戏内按盾牌分别设置：

- **Up / down**：世界竖直方向，单位 cm，向上为正。
- **Behind / forward**：沿 LBTD 当帧灯光瞄准方向，单位 cm，向后为正、向前为负。
- **Right / left**：沿灯光方向的水平右向量，单位 cm，向右为正。

这些轴与 LBTD 的枪灯位置设置一致；补丁只替换「基准点」，不重写 LBTD 的灯光风格与致盲逻辑。

### 盾手拿着没有原生灯的手枪时

HRT 盾手（例如 `HRT Shield HS Lvl IIIA`）默认可能拿一把没有 `hasLaser="true"` 的 `1911 HRT`。LBTD 只对“带灯”的武器计算灯光。

配置项 `force_gun_light=1`（默认）会在该盾手的 `Human_Client::Update` 期间临时把其当前枪械模板视为带灯，使 LBTD 正常生成开火/交战灯光；本次更新返回后立即恢复。这个字段属于共享的枪械模板，所以补丁只在这一次调用期间临时修改，其他时间不改动它。关闭该选项可避免临时补灯，但那样只有原本带灯的枪才能触发盾灯。

`hasLaser` 同时也是游戏和 LBTD 判断“这把枪有激光”的标记，因此补丁在本次 `Update` 结束后还会清掉由此产生的枪械激光射线（并将枪械自带的激光灯禁用），效果等同于 LBTD 自己的 `HideLaser`。LBTD 的盾牌战术灯是另一组独立实体，不受影响。这样无原厂激光的枪被临时补灯后，只会得到盾牌战术灯，不会额外出现一条枪械激光。

## 自动识别 shield_light 盾牌

`auto_detect=1`（默认）时，补丁在启动阶段扫描以下位置中 `equipment` 目录下的 `*.xml`：

- 游戏的 `data\equipment`；
- 游戏目录下的 `mods`、`mods_upload` 和 `mods_native` 中每个已安装模组的 `equipment`；
- 当前 Steam 库的 `steamapps\workshop\content\1239080` 下每个已安装 Workshop 模组的 `equipment`。

它会在 `<Shield>` 块内查找带 `attachSlot="shield_light"` 的 `<RenderObject3D>`，例如：

```xml
<Shield name="My New Shield" inventoryBinding="SupportGear1" ...>
    <RenderObject3D model="data/models/equipment/my_shield.khm"
                    diffuseTex="data/models/equipment/my_shield.dds"
                    attachSlot="prop_back_rifle">
        ...
    </RenderObject3D>
    <RenderObject3D model="data/models/equipment/my_shield_light.khm"
                    diffuseTex="data/textures/fx/light_flare_01.dds"
                    blendMode="add"
                    attachSlot="shield_light"/>
</Shield>
```

找到的 `<Shield name="...">` 会自动加入绑定并使用 helper `shield_light`，不需要把名称硬编码进代码。XML 注释中的内容会被忽略，常见的 XML 实体（如 `&amp;`）会被解码。

规则：

- 如果盾牌名已在 `[shields]` 中手动绑定，手动配置优先，不会被自动识别覆盖。
- 如果在 `[shields]` 中把某盾牌设为 `=off`，自动识别也不会重新加回它。
- 自动识别本身不写回 `[shields]`；它只让当前启动可用的盾牌参与补灯。需要固定绑定、覆盖 helper 名或禁用时，再手动写入配置。
- 自动识别只检查 XML 的 `attachSlot` 名字；装备进入场景后仍必须能从模型骨架取到同名节点，否则日志会报 `shield helper not found` 并回退到 LBTD 原来的发光位置。
- 新增或修改 XML 后需要重启游戏才会重新扫描。扫描所有已安装模组，不判断该模组当时是否启用；未启用模组里的盾牌不会出现在任务中，因此不会造成实际影响。

## 配置

首次运行会在 dk2ml 的配置目录创建：

```text
%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\LBTD_HRT_Shield_COMP_Patch\settings.ini
```

本仓库也附带同样的默认文件：[defaults/settings.ini](defaults/settings.ini)。修改后需要**完全退出并重新启动游戏**；游戏内面板调整的偏移会自动保存回这个文件。

默认内容：

```ini
[general]
enabled=1
force_gun_light=1
auto_detect=1
debug_log=0

[shields]
HRT Shield HS Lvl IIIA=shield_light
HRT Shield Rifle Lvl III++=shield_light
FBI Shield HS Lvl IIIA=shield_light

[shield_offsets]
HRT Shield HS Lvl IIIA=0.00,0.00,0.00
HRT Shield Rifle Lvl III++=0.00,0.00,0.00
FBI Shield HS Lvl IIIA=0.00,0.00,0.00

```

### 绑定盾牌

在 `[shields]` 中一行绑定一个盾牌：

```ini
<盾牌 Equipment Template 名称>=<该盾牌模型上的 helper/attachSlot 名称>
```

- 键名必须与 XML 中 `<Shield name="...">` 的 `name` 完全一致（不区分 ASCII 大小写）。
- 只写盾牌名，或者写 `=shield_light`、`=on`、`=1`，都等价于 `shield_light`。
- 写 `=off`、`=0`、`=none` 可禁用一行，并同时阻止自动识别重新启用它。
- 例如要固定绑定另一个 helper 名：

```ini
My Custom Shield=my_light_helper
```

（前提是它的模型骨架确实提供对应 helper。）

### 每面盾牌的偏移

`[shield_offsets]` 中每行是 `盾牌模板名=上/下,后/前,右/左`，三个值都以 cm 计：

```ini
[shield_offsets]
My New Shield=1.50,-2.00,3.50
```

- 数值顺序是 `heightCm, backCm, sideCm`；含义见上文“坐标基准”。
- `0,0,0` 表示精确使用 `shield_light` helper 的世界坐标。
- 范围：上下 `-20..20` cm，后/前 `-20..50` cm，右/左 `-20..20` cm。
- 没有写偏移条目的已绑定盾牌使用 `0,0,0`。

### 其他选项

| 选项 | 默认 | 说明 |
|---|---:|---|
| `enabled` | `1` | 总开关。关闭后不安装任何 hook。 |
| `force_gun_light` | `1` | 盾手当前枪械没有原生灯时，临时把它按带灯处理，让 LBTD 能生成盾灯光源；结束时隐藏因此产生的枪械激光。 |
| `auto_detect` | `1` | 自动扫描已安装装备 XML，绑定使用 `attachSlot="shield_light"` 的盾牌。 |
| `debug_log` | `0` | 输出首次到达的 LBTD `Lights_Show` 调用、绑定列表和自动识别到的新增绑定；缺失 helper 与原点拒绝会直接以普通日志报告。 |

## 游戏内调整位置

任务进行中按 `Esc`，点击 Esc 菜单里的 **SHLD** 按钮，打开 `Shield Light Positions` 面板：

1. 在 `Shield` 下拉框中选择要调整的盾牌（列表包含手动绑定和自动识别的盾牌）。
2. 拖动三个滑块实时调整该盾牌的灯光原点。灯光由 LBTD 每帧重新计算，调整立即生效。
3. 面板下方的 `Reset this shield to 0, 0, 0` 恢复为精确 helper 点。
4. 点击 `Close` 或关闭窗口。修改会在停止拖动约 0.5 秒后自动保存到用户配置的 `[shield_offsets]`，关闭窗口时立即保存。`[shield_offsets]` 以外的段落、手动绑定和注释不会被重写。

面板只在任务运行中可用，并会根据 ImGui 是否需要鼠标/键盘来决定是否捕获游戏输入，避免调整时误点击地图。

调整满意后，要把这些值作为其他玩家看到的默认值，还需把 `[shield_offsets]` 中对应条目同步到本模组的 `defaults/settings.ini`（以及打包/发布时的副本）。游戏不会把本地调整写回模组的默认文件。

## 武器灯与盾牌灯同时存在时

**当前版本采用“盾牌优先”。** 只要配置绑定了盾牌并且它正被持握，LBTD 在盾手上原本用于枪灯的那一路光会改用盾牌 `shield_light` 作为发光点；它不会另外再生成第二套枪灯光束。枪械自身的光瞄激光（如果 LBTD 中已打开）仍按 LBTD 的正常行为显示。

LBTD 的单角色灯光状态只有一个光源槽，因此“同时从枪口和盾牌各发一束独立战术灯”还没有实现；当前版本按要求优先保证盾牌灯工作。

## 兼容性与 LBTD 更新

- 本补丁不写死 `dk2_lightblind.dll` 的 RVA，也不复制、重写 LBTD 的灯光或致盲逻辑。
- 启动时在已加载的 `dk2_lightblind.dll` 中查找 LBTD 的 `Lights_Show`：利用该函数内联的相位常数 `0.6180339887` 定位引用它的浮点指令，再通过 PE `.pdata` 异常展开表回溯到真实函数入口；找不到时尝试两组已知的 `Lights_Show` 序言签名。
- 因此 LBTD 重新编译、地址变化，通常不需要更新本补丁。若未来 LBTD 完全改写了 `Lights_Show` 的实现，补丁会在日志中明确写出定位失败并**安全停用**，不会乱挂钩子。
- 由于直接沿用 LBTD 的致盲流程，在 LBTD 中关闭“Light blinds”会同时关闭盾牌的致盲；在 LBTD 中调整灯光颜色、射程、闪烁和致盲参数会同步作用于盾牌。
- 如果 LBTD 的按枪灯光覆盖把该武器设成了关闭，LBTD 不会请求开灯，本补丁不会绕过这个用户选择。

## 验证日志

启用并重启后，`dk2ml.log` 中应出现类似：

```text
[LBTD_HRT_Shield_COMP_Patch.dll] config: ...\LBTD_HRT_Shield_COMP_Patch\settings.ini (3 manual shield binding(s), enabled=1, force_gun_light=1, auto_detect=1, debug_log=0)
[LBTD_HRT_Shield_COMP_Patch.dll] auto-detect: N equipment XML file(s) read, M shield template(s), K with attachSlot 'shield_light'; U unique shield(s), added A binding(s), total T
[LBTD_HRT_Shield_COMP_Patch.dll] ready: LBTD Lights_Show RVA 0x19040 via phase constant xref + pdata; 3 shield binding(s); force_gun_light=1; shield origin has priority over the firearm light
[LBTD_HRT_Shield_COMP_Patch.dll] gun-light assist: human 124 uses shield 'HRT Shield HS Lvl IIIA'; firearm '1911 HRT' is treated as light-capable for this update
[LBTD_HRT_Shield_COMP_Patch.dll] shield light active: human 124, shield 'HRT Shield HS Lvl IIIA', helper 'shield_light', origin (6.23, 1.44, 2.12), offset (up 0.00, back 0.00, right 0.00) cm
```

实际扫描文件数取决于已安装模组，`added` 为自动识别新增的绑定数。

`RVA` 是运行时的诊断值，会随 LBTD 构建变化。如果只有 `ready` 而没有 `shield light active`，先确认：

1. 盾牌模板名和配置完全一致；
2. 盾牌处于持握/装备状态；
3. 检查是否出现 `shield helper not found: ... helper 'shield_light'`。若出现，说明该盾牌的当前模型/渲染对象没有返回这个节点，或装备尚未进入可查询状态；
4. 检查是否出现 `shield light origin rejected: ...`。它会打印 helper 的模型局部坐标、合成后的世界坐标、角色坐标和距离；超过 5 米的异常结果会被拒绝，以免把灯光放到错误位置；
5. 用 `debug_log=1` 还可看到 `LBTD Lights_Show reached for human ...`，用于确认 LBTD 的灯光调用确实到达了补丁；
6. 检查 LBTD 对当前武器是否明确关闭了灯光。

仓库自带三组离线测试：`tools\locate_test.cpp` 在已安装 LBTD 和两套源码构建上定位 `Lights_Show`；`tools\config_test.cpp` 验证配置解析、偏移钳制、自动识别后偏移应用和保存格式；`tools\discovery_test.cpp` 验证盾牌 XML 解析和 `attachSlot="shield_light"` 识别。dk2ml 的 `symtest` 对最终 DLL 的 manifest、PDB 字段解析、ImGui 绑定和初始化 dry-run 通过。**1.1.0 的自动扫描和游戏内面板尚未在真实关卡中实测**，首次启用后请按上面的日志与画面确认。

## 已知限制

- 同一名盾手不能同时发射独立的枪灯和盾牌灯，目前盾牌优先。
- 盾灯光源仍是一盏 LBTD 灯，因此它不改变 LBTD 的 TTL、眩光判定、距离衰减或声音规则。
- 自动识别只支持 `attachSlot="shield_light"`；使用其他 attachSlot 名时需要手动写入 `[shields]`，且模型骨架必须存在该 helper。
- 自动识别在启动时完成，任务中不会热加载新 XML。
- 如果盾手没有持枪或当前物品不是枪械，LBTD 不会生成枪灯，本补丁也不会为这种状态另建一盏灯。
- 临时补灯利用共享的 `EqpFirearm_Template::hasLaser`，只在盾手这一次 `Update` 内生效。无原厂激光的枪在本次更新后不会再显示由该标记导致的枪械激光；原本带激光的枪，其可见/IR 激光仍按 LBTD 的正常规则显示。若不需要为无灯枪临时开灯，可设置 `force_gun_light=0`。

## 构建与文件

- `src/Plugin.cpp`：LBTD hook、盾牌查找、世界坐标与偏移、游戏内面板。
- `src/LBTDLocator.cpp`：不写死地址的 LBTD `Lights_Show` 定位器。
- `src/ShieldXml.cpp`：装备 XML 扫描与 `shield_light` 盾牌识别。
- `src/Config.cpp`：配置解析、偏移表与保存。
- `tools/locate_test.cpp`：离线验证定位器的小工具（用 `LoadLibraryW` 加载 `dk2_lightblind.dll`）。
- `tools/discovery_test.cpp`、`tools/config_test.cpp`：XML 识别与配置/保存的离线测试。
- `defaults/settings.ini`：默认绑定与偏移配置。
- `dk2ml/`：随附的 dk2ml SDK 头文件。

构建使用 CMake + MSVC x64 / NMake（或 Ninja），输出 `native\LBTD_HRT_Shield_COMP_Patch.dll`。

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\build.ps1
powershell -ExecutionPolicy Bypass -File .\tools\install.ps1
```

## 许可

本补丁源码采用 MIT License。随附的 `dk2ml` 头文件版权属于其原作者（见 `dk2ml/LICENSE`）。LBTD 本身及其资源不属于本仓库；本补丁只在运行时调用已加载的 LBTD 功能。
