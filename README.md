# LBTD&HRT Shield COMP Patch

Door Kickers 2 的 dk2ml 原生插件，把 **Light Blind - Tactical Dazzle（LBTD）** 的战术灯、爆闪、光锥、护眼致盲与闪光弹式眩晕接到盾牌上。

它不改写 LBTD，也不复制一整套灯光/致盲实现：补丁只把 LBTD 自己 `Lights_Show` 使用的发光位置改到盾牌的 `shield_light` 挂点，其余仍由 LBTD 计算。

## 前置条件

- Door Kickers 2 1.16（游戏版本 116）和 dk2ml（Modloader API 3 或更高）。
- 已启用 **Light Blind - Tactical Dazzle**（Workshop 3865620245）。本补丁依赖它的 `dk2_lightblind.dll`，不依赖它的具体版本号。
- 使用默认绑定时需要 **FBI HRT**，因为默认写的是 HRT 的盾牌模板名。
- 不要同时启用 era's Lights and Lasers；这是 LBTD 本身的限制。

## 安装

1. 把本目录复制到 `<DoorKickers2>\mods_upload\LBTD&HRT Shield COMP Patch`。
2. 在游戏的 **Mods** 菜单中启用 **LBTD&HRT Shield COMP Patch**。
3. **完全退出游戏并重新启动**（dk2ml 菜单里的重启选项不会加载新的 DLL 模组）。

## 工作方式

装备了已绑定盾牌时，补丁在游戏运行时找到 LBTD 的 `Lights_Show`，把它的灯光原点替换为：

```text
Human_Client::GetHelperNodeForEqp(SupportGearX, "shield_light")
```

返回的盾牌挂点世界坐标。helper 节点的 `matGlobal` 是角色模型空间中的矩阵，补丁按游戏自己的枪口查询方式，用角色的 `m_origin / m_left / m_up / m_forward / m_scale` 再合成一次世界坐标。发光方向仍是 LBTD 当帧计算出的瞄准方向，因此颜色、亮度、光锥、闪烁/爆闪、交战自动开灯、开关音效、护眼判定、距离衰减、多灯叠加、喊叫、投降和眩晕全部沿用 LBTD 本体及你在 LBTD 设置面板里的参数。

### 盾手拿着没有原生灯的手枪时

HRT 盾手（例如 `HRT Shield HS Lvl IIIA`）默认可能拿一把没有 `hasLaser="true"` 的 `1911 HRT`。LBTD 只对“带灯”的武器计算灯光。

配置项 `force_gun_light=1`（默认）会在该盾手的 `Human_Client::Update` 期间临时把其当前枪械模板视为带灯，使 LBTD 正常生成开火/交战灯光；本次更新返回后立即恢复。这个字段属于共享的枪械模板，所以补丁只在这一次调用期间临时修改，其他时间不改动它。关闭该选项可避免临时补灯，但那样只有原本带灯的枪才能触发盾灯。

`hasLaser` 同时也是游戏和 LBTD 判断“这把枪有激光”的标记，因此补丁在本次 `Update` 结束后还会清掉由此产生的枪械激光射线（并将枪械自带的激光灯禁用），效果等同于 LBTD 自己的 `HideLaser`。LBTD 的盾牌战术灯是另一组独立实体，不受影响。这样无原厂激光的枪被临时补灯后，只会得到盾牌战术灯，不会额外出现一条枪械激光。

## 配置

首次运行会在 dk2ml 的配置目录创建：

```text
%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\LBTD_HRT_Shield_COMP_Patch\settings.ini
```

本仓库也附带同样的默认文件：[defaults/settings.ini](defaults/settings.ini)。修改后需要**完全退出并重新启动游戏**。

默认内容：

```ini
[general]
enabled=1
force_gun_light=1
debug_log=0

[shields]
HRT Shield HS Lvl IIIA=shield_light
HRT Shield Rifle Lvl III++=shield_light
FBI Shield HS Lvl IIIA=shield_light
```

### 绑定盾牌

在 `[shields]` 中一行绑定一个盾牌：

```ini
<盾牌 Equipment Template 名称>=<该盾牌模型上的 helper/attachSlot 名称>
```

- 键名必须与 XML 中 `<Shield name="...">` 的 `name` 完全一致（不区分 ASCII 大小写）。
- 值是 `attachSlot` 的节点名；HRT 的 HS 和 Rifle 盾牌都是 `shield_light`。
- 只写盾牌名，或者写 `=shield_light`、`=on`、`=1`，都等价于 `shield_light`。
- 写 `=off`、`=0`、`=none` 可禁用一行；删除该行也可以。
- 例如要额外绑定 PD 盾牌，添加：

```ini
HRT Shield PD Lvl IIIA=shield_light
```

（前提是它的模型确实提供 `shield_light` helper。）

### 其他选项

| 选项 | 默认 | 说明 |
|---|---:|---|
| `enabled` | `1` | 总开关。关闭后不安装任何 hook。 |
| `force_gun_light` | `1` | 盾手当前枪械没有原生灯时，临时把它按带灯处理，让 LBTD 能生成盾灯光源；结束时隐藏因此产生的枪械激光。 |
| `debug_log` | `0` | 输出首次到达的 LBTD `Lights_Show` 调用和绑定列表；缺失 helper 与原点拒绝会直接以普通日志报告。 |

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
[LBTD_HRT_Shield_COMP_Patch.dll] config: ...\LBTD_HRT_Shield_COMP_Patch\settings.ini (3 shield binding(s), enabled=1, force_gun_light=1, debug_log=0)
[LBTD_HRT_Shield_COMP_Patch.dll] ready: LBTD Lights_Show RVA 0x19040 via phase constant xref + pdata; 3 shield binding(s); force_gun_light=1; shield origin has priority over the firearm light
[LBTD_HRT_Shield_COMP_Patch.dll] gun-light assist: human 124 uses shield 'HRT Shield HS Lvl IIIA'; firearm '1911 HRT' is treated as light-capable for this update
[LBTD_HRT_Shield_COMP_Patch.dll] shield light active: human 124, shield 'HRT Shield HS Lvl IIIA', helper 'shield_light', origin (x, y, z)
```

`RVA` 是运行时的诊断值，会随 LBTD 构建变化。如果只有 `ready` 而没有 `shield light active`，先确认：

1. 盾牌模板名和配置完全一致；
2. 盾牌处于持握/装备状态；
3. 检查是否出现 `shield helper not found: ... helper 'shield_light'`。若出现，说明该盾牌的当前模型/渲染对象没有返回这个节点，或装备尚未进入可查询状态；
4. 检查是否出现 `shield light origin rejected: ...`。它会打印 helper 的模型局部坐标、合成后的世界坐标、角色坐标和距离；超过 5 米的异常结果会被拒绝，以免把灯光放到错误位置；
5. 用 `debug_log=1` 还可看到 `LBTD Lights_Show reached for human ...`，用于确认 LBTD 的灯光调用确实到达了补丁；
6. 检查 LBTD 对当前武器是否明确关闭了灯光。

本仓库版本目前做过两项离线验证：`tools\locate_test.cpp` 在已安装的 LBTD 和两套源码构建上都能定位 `Lights_Show`；dk2ml 的 `symtest` 对最终 DLL 的 manifest、PDB 字段解析和初始化 dry-run 通过。**尚未在游戏内实测**，因此首次启用后仍应按上面的日志确认盾牌挂点、临时补灯和眩晕表现。

## 已知限制

- 同一名盾手不能同时发射独立的枪灯和盾牌灯，目前盾牌优先。
- 盾灯光源仍是一盏 LBTD 灯，因此它不改变 LBTD 的 TTL、眩光判定、距离衰减或声音规则。
- 盾牌必须有 `equipment/xxx.xml` 里定义的 `shield_light` helper 节点；没有该节点的盾牌即使写进配置也不会移动光源。
- 如果盾手没有持枪或当前物品不是枪械，LBTD 不会生成枪灯，本补丁也不会为这种状态另建一盏灯。
- 临时补灯利用共享的 `EqpFirearm_Template::hasLaser`，只在盾手这一次 `Update` 内生效。无原厂激光的枪在本次更新后不会再显示由该标记导致的枪械激光；原本带激光的枪，其可见/IR 激光仍按 LBTD 的正常规则显示。若不需要为无灯枪临时开灯，可设置 `force_gun_light=0`。

## 构建与文件

- `src/Plugin.cpp`：配置、盾牌查找、挂点坐标、两个 hook。
- `src/LBTDLocator.cpp`：不写死地址的 LBTD `Lights_Show` 定位器。
- `tools/locate_test.cpp`：离线验证定位器的小工具（用 `LoadLibraryW` 加载 `dk2_lightblind.dll`）。
- `defaults/settings.ini`：默认绑定配置。
- `dk2ml/`：随附的 dk2ml SDK 头文件。

构建使用 CMake + MSVC x64 / NMake（或 Ninja），输出 `native\LBTD_HRT_Shield_COMP_Patch.dll`。

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\build.ps1
powershell -ExecutionPolicy Bypass -File .\tools\install.ps1
```

## 许可

本补丁源码采用 MIT License。随附的 `dk2ml` 头文件版权属于其原作者（见 `dk2ml/LICENSE`）。LBTD 本身及其资源不属于本仓库；本补丁只在运行时调用已加载的 LBTD 功能。
