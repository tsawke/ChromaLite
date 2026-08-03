# ChromaLite 预设包 / Preset packs

ChromaLite `0.3.0` 使用 UTF-8 JSON 预设包。一个文件包含 1–10 个预设（一个 `default` 加最多 9 个自定义预设），且必须恰好有一个对象设置为 `"default": true`。导入会先完整解析和校验，确认后才替换当前预设，不会接受半损坏的数据。

ChromaLite `0.3.0` uses UTF-8 JSON preset packs. A file contains 1–10 presets (one `default` plus up to nine custom presets), and exactly one object must have `"default": true`. Import is fully parsed and validated before the current preset library is replaced.

## 示例 / Example

```json
{
  "schemaVersion": 1,
  "name": "example",
  "presets": [
    {
      "id": "default",
      "name": "default",
      "default": true,
      "adjustments": {
        "brightness": 0,
        "contrast": 1.0,
        "gamma": 1.0,
        "warmth": 0,
        "backlight": 50
      },
      "shortcut": "Ctrl+Alt+0"
    }
  ]
}
```

`name` is required. `description` and `id` are optional. Pack and preset names cannot contain control characters. IDs are descriptive metadata: ChromaLite regenerates stable, unique slugs when exporting instead of preserving imported IDs byte-for-byte. The `default` object is the pack-defined default picture and is not required to be neutral.

`name` 为必填字段，`description` 与 `id` 可省略；包名和预设名不能包含控制字符。`id` 仅作为描述性元数据，ChromaLite 导出时会重新生成唯一 slug，不承诺逐字节保留导入值。`default` 表示预设包定义的默认画面，不强制为中性参数。

## 调整字段 / Adjustment fields

| 字段 / Field | 范围 / Range | 含义 / Meaning |
| --- | --- | --- |
| `brightness` | `-50…50` | 相对中性亮度偏移百分比，`0` 为中性 / Relative luma offset; `0` is neutral |
| `contrast` | `0.65…1.70` | 对比度倍率，`1.0` 为中性 / Contrast multiplier; `1.0` is neutral |
| `gamma` | `0.60…3.00` | Gamma 值，`1.0` 为中性 / Gamma value; `1.0` is neutral |
| `warmth` | `0…100` | 护眼暖度，可省略，默认 `0` / Optional warmth; default `0` |
| `backlight` | `0…100` 或 / or `null` | DDC/CI 硬件背光；省略或 `null` 表示切换时保持不变 / DDC/CI backlight; omit or use `null` to leave it unchanged |

`brightness`, `contrast` and `gamma` are required. `warmth` and `backlight` are optional.

## 快捷键 / Shortcuts

`shortcut` 可以是字符串或 `null`：

- 单独使用 `F1`–`F11` 或 `F13`–`F24`；Windows 保留的 `F12` 不可注册；
- `Ctrl`, `Alt`, `Shift`, `Win` 可组合字母、数字或导航键；
- 示例：`F10`、`Ctrl+Alt+1`、`Ctrl+Shift+Home`。

The shortcut may be a string or `null`:

- `F1`–`F11` and `F13`–`F24` can be used alone; Windows-reserved `F12` is rejected;
- `Ctrl`, `Alt`, `Shift` and `Win` can modify letters, numbers or navigation keys;
- examples: `F10`, `Ctrl+Alt+1`, `Ctrl+Shift+Home`.

Every assigned shortcut must be unique within the pack. Duplicate shortcuts are rejected before import. The optional `$schema` member is only an editor hint; `schemaVersion` is the format compatibility field used by ChromaLite.

包内所有已设置的快捷键必须唯一；重复快捷键会在导入前被拒绝。可选的 `$schema` 仅供编辑器提示，ChromaLite 以 `schemaVersion` 判断格式兼容性。

完整机器可读规范位于 [preset-pack.schema.json](preset-pack.schema.json)。根据 GammaPanel 截图制作的测试包位于 [tarkov.json](../presets/tarkov.json)，包含 / The GammaPanel-based `tarkov` sample contains:

- `default` — Gamma `1.00`、亮度 `0%`、对比度 `1.00`、`Ctrl+Alt+0`
- `indoor` — Gamma `2.60`、亮度 `0%`、对比度 `1.60`、`F10`
- `night` — Gamma `2.10`、亮度 `0%`、对比度 `1.30`、`F11`
- `outdoor` — Gamma `1.40`、亮度 `+5%`、对比度 `1.18`、`F9`
