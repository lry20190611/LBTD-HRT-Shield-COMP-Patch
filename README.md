# LBTD&HRT Shield COMP Patch

Door Kickers 2 的 dk2ml 原生插件，把 **Light Blind - Tactical Dazzle（LBTD）** 的战术灯、爆闪、光锥、护眼致盲与闪光弹式眩晕接到盾牌上。

它不改写 LBTD，也不复制一整套灯光/致盲实现：补丁只把 LBTD 自己 `Lights_Show` 使用的发光位置改到盾牌的 `shield_light` 挂点，其余仍由 LBTD 计算。1.1.0 起会自动识别装备 XML 中使用 `attachSlot="shield_light"` 的盾牌，并提供游戏内位置调整面板；1.2.0 起可为盾牌灯单独放大照明范围、光束宽度和可见光锥；1.3.0 将盾灯光束宽度倍率上限提升到 4.0x，并把调好的 HRT 盾牌位置和 FBI 复制值写入默认配置；1.4.0 起每面盾牌还可设置 1–5 束可见光柱的数量与间距，额外光柱是只用 LBTD 外观模板的纯视觉层，不增加致盲/眩晕判定，也不改动 LBTD 的灯光槽；1.4.1 将光柱间距上限提高到 50 cm；1.5.0 起 `range / beam width / cone length` 三个倍率改为逐盾牌保存和调整，`[shield_light]` 仅作为没有逐盾牌条目时的全局回退默认值；1.5.1 让 `FBI Shield HS Lvl IIIA` 的默认偏移和光柱与 `HRT Shield HS Lvl IIIA` 完全一致；1.6.0 起盾灯的照射方向改用角色的水平瞄准方向，放下枪时不再跟随枪口射向地面。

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

返回的盾牌挂点世界坐标。helper 节点的 `matGlobal` 是角色模型空间中的矩阵，补丁按游戏自己的枪口查询方式，用角色的 `m_origin / m_left / m_up / m_forward / m_scale` 再合成一次世界坐标。然后在挂点坐标上叠加按盾牌分别设置的三轴修正（未配置偏移的盾牌为 `0,0,0`）。1.4.0 起，这个修正后的点作为整排光柱的几何中心；额外的可见光柱沿灯光方向的水平右轴等距排布。

1.6.0 起，盾灯的照射方向改为角色的水平瞄准方向（`Human_Client::m_aimDirection`，取不到时退回角色 `m_forward` 的水平分量），不再使用枪械激光射线里因放下枪而产生的向下俯仰；三轴偏移和额外光柱也使用这个水平方向，LBTD 原本的 8° 下倾仍保留。枪灯本身不受影响。颜色、亮度、光锥、闪烁/爆闪、交战自动开灯、开关音效、护眼判定、距离衰减、多灯叠加、喊叫、投降和眩晕仍沿用 LBTD 本体及你在 LBTD 设置面板里的参数。1.2.0 起，盾牌灯还会在每次调用时临时乘以范围/光束倍率，再在调用返回时恢复 LBTD 的原样式；1.5.0 起这三个倍率按盾牌分别生效并保存。1.4.0 的额外光柱只复用 LBTD 的光晕/光锥精灵模板，不进入 LBTD 的 `Tracked` 灯光槽或致盲列表。

### 坐标基准与 LBTD 的枪灯偏移

LBTD 的枪灯并不是直接放在枪模型的 0,0,0 点上。它的全局枪灯默认位置是在枪焰/光束基准点后 4.0 cm、上 1.0 cm、右 3.5 cm（可在 LBTD 设置中改），而不是 0,0,0。这是为了配合枪口与枪灯的实际位置关系。

本补丁处理的是盾牌专用的 `shield_light` 节点。这个节点本身已经是灯位，因此未配置偏移时修正为 `0,0,0`，即精确落在 helper 点上；不会自动叠加 LBTD 的枪械默认偏移。若某个盾牌模型的灯位需要微调，可在游戏内按盾牌分别设置：

- **Up / down**：世界竖直方向，单位 cm，向上为正。
- **Behind / forward**：沿 LBTD 当帧灯光瞄准方向，单位 cm，向后为正、向前为负。
- **Right / left**：沿灯光方向的水平右向量，单位 cm，向右为正。

这些轴与 LBTD 的枪灯位置设置一致；补丁只替换「基准点」，不重写 LBTD 的灯光风格与致盲逻辑。

### 盾牌灯光范围

LBTD 的 `LightStyle` 有几个与“灯光射出范围”有关的参数：

- `rangeM`：照明射程，同时参与 LBTD 的致盲距离判定。
- `widthDeg`：光束/眩光锥宽度。
- `coneLengthM`：可见光锥的长度，仍会被墙体命中距离截断。

补丁为**每面盾牌**提供可独立调整的三个倍率（1.5.0 起逐盾牌保存），默认 `range 1.5x / width 2.0x / cone 2.0x`，即盾灯比 LBTD 的当前枪灯设置照得更远、光束更宽、可见光锥更长。倍率是乘在 LBTD 当前全局灯光样式上的，所以修改 LBTD 的颜色、亮度、基础范围、闪烁或致盲参数仍会作用于盾牌。最终值限制为：射程 `2..50 m`、光束宽度 `10..179 deg`、光锥长度 `0.5..20 m`。宽度倍率可调范围是 `0.5..4.0x`；最终全角在 179° 封顶，避免超过 LBTD 致盲代码接受的范围。

每次 `Lights_Show` 只对当前这一名盾手的调用临时修改这三个字段，返回后立刻恢复 LBTD 原值，因此不会改变其他持枪士兵的枪灯。`range` 和 `width` 的倍率也会改变盾牌灯的致盲距离/致盲锥，因为 LBTD 的 `Blind_AddLight` 使用同一个样式；`cone length` 只影响可见光锥。所有倍率设为 `1.0x` 即完全沿用 LBTD。

这套功能通过 `LightStyle` 的字段布局读写参数；补丁启动时会检查布局特征。若未来 LBTD 重排了这些字段，日志会写出 `LBTD LightStyle layout was not recognized`，此时只停用范围倍率，盾灯原点替换仍然有效。

### 多光柱（1.4.0）

每面盾牌可以设置 1–5 束可见光柱（数量包含 LBTD 主光柱），以及相邻光柱的间距（`0–50 cm`）：

```ini
[shield_beams]
HRT Shield HS Lvl IIIA=2,36.90
HRT Shield Rifle Lvl III++=4,3.70
FBI Shield HS Lvl IIIA=2,36.90
```

- **主光柱仍然是 LBTD 原生那一盏灯**：照亮、致盲、爆闪、护眼、喊叫/投降/眩晕等全部沿用 LBTD。额外光柱是补丁创建的附加精灵，不写入 LBTD 的 `Tracked` 灯光槽或致盲列表，因此不会叠加致盲/眩晕时长，也不会影响 LBTD 对多灯、TTL 或爆闪的跟踪。
- 额外光柱复用 LBTD 自己的 `dk2ml_vlasers_glow` / `dk2ml_vlasers_cone` 模板创建独立实体（本地运行时实体），并匹配主灯当帧的颜色、亮度闪烁、光锥宽度/长度和相机可见角度。它们不是游戏原生的带阴影 `Light Spot`，因此只贡献可见的光晕与光锥，不投射阴影。
- 光柱数组以该盾牌调好的灯光点（helper + 偏移）为几何中心，沿灯光瞄准方向的水平右向量等距排开。数量为偶数时，LBTD 主光柱会偏离中心半个间距，使整排仍然居中。
- 所有额外光柱与主光柱共用同一个射程/墙体截断距离（LBTD 传入的 `reach`），不会各自做射线检测；主光柱被墙挡住时，额外光柱也停在相同的距离。
- 主灯关闭、爆闪熄灭阶段、盾手被删除或任务切换时，补丁会隐藏或销毁额外精灵。若游戏回收了本地实体，会在下次开灯时重建。
- 如果 LBTD 没有加载这两个精灵模板（例如未来版本改名或删除），补丁会记录一次警告并停用额外光柱，主光柱和致盲继续由 LBTD 正常工作。**数量为 1 时不创建任何额外实体。**

### 放下枪时不再射向地面（1.6.0）

士兵靠近障碍物时会自动放下枪，LBTD 原本把枪械激光射线的朝向当作盾灯方向，因此枪口一低，盾灯也会跟着射向地面。1.6.0 起：

- 盾灯方向改为角色的水平瞄准方向（`Human_Client::m_aimDirection` 的 x/z 分量），不再使用枪械射线中因放下枪产生的向下俯仰。
- 如果 `m_aimDirection` 不可用或长度为零，依次退回角色 `m_forward` 的水平分量和枪械射线的水平分量，保证盾灯不因放枪动作指向地面。
- 三轴偏移（后/前、右/左）和额外光柱也使用同一个水平方向；LBTD 原本的 8° 向下倾角仍由 LBTD 自己加上。
- 此改动只作用于盾牌灯；枪械灯本身不受影响。放下枪时盾灯仍然点亮，只是不跟随枪口向下，不会自动关闭。
- 开启 `debug_log=1` 时，首次检测到枪械射线明显向下会输出一行 `shield light kept horizontal for a lowered gun` 调试日志，便于确认修复是否触发。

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

本仓库也附带同样的默认文件：[defaults/settings.ini](defaults/settings.ini)。修改后需要**完全退出并重新启动游戏**；游戏内面板调整的偏移、光柱数量/间距和逐盾牌灯光倍率会自动保存回这个文件。

默认内容：

```ini
[general]
enabled=1
force_gun_light=1
auto_detect=1
debug_log=1

[shields]
HRT Shield HS Lvl IIIA=shield_light
HRT Shield Rifle Lvl III++=shield_light
FBI Shield HS Lvl IIIA=shield_light

[shield_offsets]
HRT Shield HS Lvl IIIA=0.60,-6.70,-3.80
HRT Shield Rifle Lvl III++=6.70,-7.30,-3.80
FBI Shield HS Lvl IIIA=0.60,-6.70,-3.80

[shield_light]
range_scale=1.50
width_scale=2.00
cone_length_scale=2.00

[shield_beam_scales]
HRT Shield HS Lvl IIIA=1.50,2.00,2.00
HRT Shield Rifle Lvl III++=1.50,2.00,2.00
FBI Shield HS Lvl IIIA=1.50,2.00,2.00

[shield_beams]
; Total light columns (1..5, including the main LBTD beam), spacing in cm (0..50) along the light's right axis.
; Extra columns are visual-only; the main LBTD beam keeps blind/strobe logic.
HRT Shield HS Lvl IIIA=2,36.90
HRT Shield Rifle Lvl III++=4,3.70
FBI Shield HS Lvl IIIA=2,36.90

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
- 1.5.1 的默认偏移：`HRT Shield HS Lvl IIIA = 0.60,-6.70,-3.80`，`HRT Shield Rifle Lvl III++ = 6.70,-7.30,-3.80`，`FBI Shield HS Lvl IIIA = 0.60,-6.70,-3.80`。`FBI Shield HS Lvl IIIA` 在 XML 中使用与 `HRT Shield HS Lvl IIIA` 相同的 `hs_shield_hrt.khm` 模型和 `shield_light` attachSlot，因此两者的默认偏移与光柱保持一致。

### 盾牌灯光范围倍率（全局回退与逐盾牌）

`[shield_light]` 是全局回退值，只在某个盾牌没有自己的 `[shield_beam_scales]` 条目时使用；它仍然乘在 LBTD 当帧的灯光参数上：

```ini
[shield_light]
range_scale=1.50
width_scale=2.00
cone_length_scale=2.00
```

- `1.00` 表示完全使用 LBTD 当前设置；`1.50` 即放大到 1.5 倍。
- 每面盾牌的独立倍率写在 `[shield_beam_scales]`，每行格式是 `盾牌模板名=range倍率,width倍率,cone长度倍率`：

```ini
[shield_beam_scales]
HRT Shield HS Lvl IIIA=1.50,2.00,2.00
HRT Shield Rifle Lvl III++=1.50,2.00,2.00
FBI Shield HS Lvl IIIA=1.50,2.00,2.00
```

- 三个倍率可在游戏内 SHLD 面板按当前盾牌调整，范围分别是 `0.5..3.0x`、`0.5..4.0x`、`0.5..3.0x`；超出范围会被夹到极限。
- 默认值使盾灯比 LBTD 的枪灯照得更远（1.5 倍射程）、宽度为 2 倍、可见光锥为 2 倍长度；宽度滑块最高可到 4 倍（最终全角上限 179°）。
- 自动识别、手动绑定或新出现的盾牌如果没有 `[shield_beam_scales]` 条目，会使用 `[shield_light]` 的三项回退值。

### 每面盾牌的光柱数量与间距

`[shield_beams]` 中每行是 `盾牌模板名=数量,间距cm`：

```ini
[shield_beams]
HRT Shield HS Lvl IIIA=2,36.90
```

- 数量含 LBTD 主光柱，范围 `1..5`。1.5.1 的默认值：`HRT Shield HS Lvl IIIA` 为 `2,36.90`（额外一束），`HRT Shield Rifle Lvl III++` 为 `4,3.70`（额外三束），`FBI Shield HS Lvl IIIA` 为 `2,36.90`（额外一束，与 HRT HS 相同）。设为 `3` 即额外显示两束，设为 `5` 即额外显示四束；设为 `1` 时不创建额外精灵。
- 间距沿灯光方向的水平右轴，范围 `0..50 cm`；没有写 `[shield_beams]` 条目的盾牌使用 `5.00 cm`。1.5.1 的三个默认值如上面所示。间距为 0 时所有光柱重合。
- 整排以该盾牌调好的灯光点为几何中心；偶数数量时主光柱偏移半个间距。
- 光柱数量/间距与范围/宽度/光锥倍率都按盾牌保存；`[shield_light]` 只是没有逐盾牌条目时的回退默认值。
- 光柱数量与间距只在 `Lights_Show` 被 LBTD 调用时渲染；主灯本身不亮时不会因为配置了数量而单独亮起。
- 如果某项写错或超出范围，解析时会回到默认或夹到极限；按盾牌名（ASCII 大小写不敏感）匹配已绑定盾牌，未知或未绑定的盾牌名不会生效。

### 其他选项

| 选项 | 默认 | 说明 |
|---|---:|---|
| `enabled` | `1` | 总开关。关闭后不安装任何 hook。 |
| `force_gun_light` | `1` | 盾手当前枪械没有原生灯时，临时把它按带灯处理，让 LBTD 能生成盾灯光源；结束时隐藏因此产生的枪械激光。 |
| `auto_detect` | `1` | 自动扫描已安装装备 XML，绑定使用 `attachSlot="shield_light"` 的盾牌。 |
| `debug_log` | `1` | 输出首次到达的 LBTD `Lights_Show` 调用、绑定列表和自动识别到的新增绑定；缺失 helper 与原点拒绝会直接以普通日志报告。不需要这些诊断日志时可改为 `0`。 |

## 游戏内调整位置

任务进行中按 `Esc`，点击 Esc 菜单里的 **SHLD** 按钮，打开 `Shield Light Positions` 面板：

1. 在 `Shield` 下拉框中选择要调整的盾牌（列表包含手动绑定和自动识别的盾牌）。
2. 拖动三个位置滑块实时调整该盾牌的灯光原点。灯光由 LBTD 每帧重新计算，调整立即生效。
3. `Beam count`（1–5，含 LBTD 主光柱）和 `Beam spacing`（0–50 cm）按当前盾牌调整额外可见光柱。默认值因盾牌而异：HRT HS `2, 36.90`、HRT Rifle `4, 3.70`、FBI HS `2, 36.90`；调到 2 或以上会立即出现额外光柱。
4. `Reset extra columns` 恢复为 `1, 5.00`（仅主光柱），不是恢复 1.5.1 的逐盾牌默认值；要回到默认预设，请按第 3 步填写或重新复制默认配置。
5. 同一面板下方还有 `Range / Beam width / Cone length multiplier` 三个滑块，按当前盾牌调整该盾牌的倍率；默认 `1.5x / 2.0x / 2.0x`。修改只影响选中的盾牌。
6. `Reset this shield to 0, 0, 0` 恢复该盾牌的位置；`Reset this shield's beam multipliers` 恢复为 `[shield_light]` 的全局回退倍率。
7. 点击 `Close` 或关闭窗口。修改会在停止拖动约 0.5 秒后自动保存到用户配置的 `[shield_offsets]`、`[shield_beam_scales]`、`[shield_beams]` 和 `[shield_light]`，关闭窗口时立即保存。这四个段落以外的内容、手动绑定和注释不会被重写。

面板只在任务运行中可用，并会根据 ImGui 是否需要鼠标/键盘来决定是否捕获游戏输入，避免调整时误点击地图。

调整满意后，要把这些值作为其他玩家看到的默认值，还需把 `[shield_offsets]`、`[shield_beam_scales]`、`[shield_beams]` 和 `[shield_light]` 中对应内容同步到本模组的 `defaults/settings.ini`（以及打包/发布时的副本）。游戏不会把本地调整写回模组的默认文件。

## 武器灯与盾牌灯同时存在时

**当前版本采用“盾牌优先”。** 只要配置绑定了盾牌并且它正被持握，LBTD 在盾手上原本用于枪灯的那一路光会改用盾牌 `shield_light` 作为发光点；它不会另外再生成第二套枪灯光束。枪械自身的光瞄激光（如果 LBTD 中已打开）仍按 LBTD 的正常行为显示。

LBTD 的单角色灯光状态只有一个光源槽，因此“同时从枪口和盾牌各发一束独立战术灯”还没有实现；当前版本按要求优先保证盾牌灯工作。1.4.0 的额外光柱只是围绕盾牌点的可见精灵，不占用 LBTD 的第二光源槽，也不是第二盏会致盲的灯。

## 兼容性与 LBTD 更新

- 本补丁不写死 `dk2_lightblind.dll` 的 RVA，也不复制、重写 LBTD 的灯光或致盲逻辑。
- 启动时在已加载的 `dk2_lightblind.dll` 中查找 LBTD 的 `Lights_Show`：利用该函数内联的相位常数 `0.6180339887` 定位引用它的浮点指令，再通过 PE `.pdata` 异常展开表回溯到真实函数入口；找不到时尝试两组已知的 `Lights_Show` 序言签名。
- 因此 LBTD 重新编译、地址变化，通常不需要更新本补丁。若未来 LBTD 完全改写了 `Lights_Show` 的实现，补丁会在日志中明确写出定位失败并**安全停用**，不会乱挂钩子。
- 由于直接沿用 LBTD 的致盲流程，在 LBTD 中关闭“Light blinds”会同时关闭盾牌的致盲；在 LBTD 中调整灯光颜色、射程、闪烁和致盲参数会同步作用于盾牌。
- 如果 LBTD 的按枪灯光覆盖把该武器设成了关闭，LBTD 不会请求开灯，本补丁不会绕过这个用户选择。
- 1.4.0 的额外光柱由补丁创建、更新和销毁，只复用 LBTD 的 `dk2ml_vlasers_glow` / `dk2ml_vlasers_cone` 精灵模板；不调用 LBTD 的 `Blind_AddLight`，也不读写 LBTD 的 `Tracked` 灯光槽、TTL、爆闪或多灯光叠加状态，因此不会额外致盲、眩晕、喊叫或触发灯光音效。
- 若未来版本 LBTD 改名或删除这两个精灵模板，补丁会记录一次警告并停用额外光柱；主光柱和致盲仍由 LBTD 正常工作。

## 验证日志

启用并重启后，`dk2ml.log` 中应出现类似：

```text
[LBTD_HRT_Shield_COMP_Patch.dll] config: ...\LBTD_HRT_Shield_COMP_Patch\settings.ini (3 manual shield binding(s), enabled=1, force_gun_light=1, auto_detect=1, debug_log=1)
[LBTD_HRT_Shield_COMP_Patch.dll] shield light beam defaults: range 1.50x, width 2.00x, cone length 2.00x
[LBTD_HRT_Shield_COMP_Patch.dll] auto-detect: N equipment XML file(s) read, M shield template(s), K with attachSlot 'shield_light'; U unique shield(s), added A binding(s), total T
[LBTD_HRT_Shield_COMP_Patch.dll] ready: LBTD Lights_Show RVA 0x19040 via phase constant xref + pdata; 3 shield binding(s); force_gun_light=1; extra_visual_columns=1; shield origin has priority over the firearm light
[LBTD_HRT_Shield_COMP_Patch.dll] gun-light assist: human 124 uses shield 'HRT Shield HS Lvl IIIA'; firearm '1911 HRT' is treated as light-capable for this update
[LBTD_HRT_Shield_COMP_Patch.dll] debug: LBTD Lights_Show reached for human 124
[LBTD_HRT_Shield_COMP_Patch.dll] debug: shield light beam: range 10.0 m -> 15.0 m, width 50 deg -> 100 deg, cone 1.5 m -> 3.0 m
[LBTD_HRT_Shield_COMP_Patch.dll] debug: shield light kept horizontal for a lowered gun: weapon ray (0.42, -0.71, 0.56) -> shield aim (0.60, 0.00, 0.80)
[LBTD_HRT_Shield_COMP_Patch.dll] shield light active: human 124, shield 'HRT Shield HS Lvl IIIA', helper 'shield_light', origin (6.23, 1.44, 2.12), offset (up 0.00, back 0.00, right 0.00) cm
```

实际扫描文件数取决于已安装模组，`added` 为自动识别新增的绑定数。`extra_visual_columns=1` 表示附加光柱层已就绪；如果它是 `0`，日志会在前面说明缺失的可选绑定或清理 hook，主光柱仍由 LBTD 照常处理。盾牌开启 2 束以上时，若日志出现 `could not create LBTD sprite template "dk2ml_vlasers_glow" ...`，说明 LBTD 的精灵模板不可用，额外光柱已停用。启用 `debug_log=1` 且首次检测到枪被放下时，还会出现 `debug: shield light kept horizontal for a lowered gun: weapon ray ... -> shield aim ...`，表示水平瞄准修复已触发。

`RVA` 是运行时的诊断值，会随 LBTD 构建变化。如果只有 `ready` 而没有 `shield light active`，先确认：

1. 盾牌模板名和配置完全一致；
2. 盾牌处于持握/装备状态；
3. 检查是否出现 `shield helper not found: ... helper 'shield_light'`。若出现，说明该盾牌的当前模型/渲染对象没有返回这个节点，或装备尚未进入可查询状态；
4. 检查是否出现 `shield light origin rejected: ...`。它会打印 helper 的模型局部坐标、合成后的世界坐标、角色坐标和距离；超过 5 米的异常结果会被拒绝，以免把灯光放到错误位置；
5. 用 `debug_log=1` 还可看到 `LBTD Lights_Show reached for human ...`，用于确认 LBTD 的灯光调用确实到达了补丁；
6. 检查 LBTD 对当前武器是否明确关闭了灯光。

仓库自带三组离线测试：`tools\locate_test.cpp` 在已安装 LBTD 和两套源码构建上定位 `Lights_Show`；`tools\config_test.cpp` 验证配置解析、位置/光束倍率与光柱数量/间距钳制、逐盾牌倍率解析/保存、自动识别后偏移应用和保存格式，并检查 FBI/HRT HS 默认值一致；`tools\discovery_test.cpp` 验证盾牌 XML 解析和 `attachSlot="shield_light"` 识别。dk2ml 的 `symtest` 对最终 DLL 的 manifest、PDB 字段解析、ImGui 绑定和初始化 dry-run 通过。**1.6.0 的水平瞄准修复尚未由我在游戏内实测**，首次启用后请按上面的画面确认。

## 已知限制

- 同一名盾手不能同时发射独立的枪灯和盾牌灯，目前盾牌优先。
- LBTD 的致盲光源仍只有主光柱一盏，因此它不改变 LBTD 的 TTL、眩光判定、距离衰减或声音规则。
- 1.6.0 起盾灯的照射方向使用角色的水平瞄准方向，不再跟随枪械灯/枪口的上下俯仰；放下枪时盾灯仍保持点亮，不会自动关闭。`m_aimDirection` 不可用时退回角色 `m_forward` 的水平分量，再退回枪械射线的水平分量。
- 盾牌的射程、宽度和光锥倍率由 `[shield_beam_scales]` 按盾牌保存；`[shield_light]` 只是没有逐盾牌条目时的回退默认值，也仍可手动编辑。
- 额外光柱是纯视觉层：不投射阴影，不增加致盲/眩晕/喊叫判定，也不触发额外的声音或 TTL。
- 所有额外光柱共用主光柱的射程和墙体截断距离（`reachM`），不会各自做射线检测；主光柱被墙挡住时，整排光柱停在相同距离。
- 额外光柱沿灯光瞄准方向的水平右向量排成一行，数组本身不随光锥俯仰旋转；每束光锥仍与主光柱指向相同方向。
- 额外光柱的数量（`1..5`，含主光柱）和间距（`0..50 cm`）按盾牌保存。1.5.1 默认值见上（HRT HS `2,36.90`、HRT Rifle `4,3.70`、FBI HS `2,36.90`），未配置 `[shield_beams]` 条目的盾牌默认 `1,5.00`；数量为 `1` 时不创建额外实体。数量上限是 5，不是任意数量。
- 额外光柱的外观依赖 LBTD 的 `dk2ml_vlasers_glow` / `dk2ml_vlasers_cone` 模板和当前 `LightStyle` 的可见性参数；如果这些模板缺失，只停用额外光柱，主光柱仍正常。
- 范围倍率依赖 LBTD 内部的 `LightStyle` 字段布局。补丁会校验布局特征；无法识别时只停用范围倍率并输出警告，不影响位置替换和致盲逻辑本身。
- 增大射程/宽度会同时增大盾灯的致盲距离/致盲锥，因为 LBTD 使用同一份 `LightStyle` 参数。
- 自动识别只支持 `attachSlot="shield_light"`；使用其他 attachSlot 名时需要手动写入 `[shields]`，且模型骨架必须存在该 helper。
- 自动识别在启动时完成，任务中不会热加载新 XML。
- 如果盾手没有持枪或当前物品不是枪械，LBTD 不会生成枪灯，本补丁也不会为这种状态另建一盏灯。
- 临时补灯利用共享的 `EqpFirearm_Template::hasLaser`，只在盾手这一次 `Update` 内生效。无原厂激光的枪在本次更新后不会再显示由该标记导致的枪械激光；原本带激光的枪，其可见/IR 激光仍按 LBTD 的正常规则显示。若不需要为无灯枪临时开灯，可设置 `force_gun_light=0`。

## 构建与文件

- `src/Plugin.cpp`：LBTD hook、盾牌查找、世界坐标与偏移、逐盾牌范围/宽度/光锥倍率、额外可见光柱、游戏内面板。
- `src/LBTDLocator.cpp`：不写死地址的 LBTD `Lights_Show` 定位器。
- `src/ShieldXml.cpp`：装备 XML 扫描与 `shield_light` 盾牌识别。
- `src/Config.cpp`：配置解析、偏移表与保存。
- `tools/locate_test.cpp`：离线验证定位器的小工具（用 `LoadLibraryW` 加载 `dk2_lightblind.dll`）。
- `tools/discovery_test.cpp`、`tools/config_test.cpp`：XML 识别与配置/保存的离线测试。
- `defaults/settings.ini`：默认绑定与偏移配置。
- `dk2ml/`：随附的 dk2ml SDK 头文件。
- `THIRD_PARTY_NOTICES.md`：附加光柱所参考/改写的 LBTD（MIT）代码的第三方许可声明。

构建使用 CMake + MSVC x64 / NMake（或 Ninja），输出 `native\LBTD_HRT_Shield_COMP_Patch.dll`。

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\build.ps1
powershell -ExecutionPolicy Bypass -File .\tools\install.ps1
```

## 许可

本补丁源码采用 MIT License。随附的 `dk2ml` 头文件版权属于其原作者（见 `dk2ml/LICENSE`）。1.4.0 的额外光柱实现参考并改写了 Light Blind - Tactical Dazzle 的 MIT 许可代码（`src/lasers/Lights.cpp`、`src/Plugin.cpp` 中的光照数学与视觉辅助逻辑），完整声明与许可证见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。LBTD 本身及其模板、贴图等资源不属于本仓库；本补丁只在运行时调用已加载的 LBTD 功能。
