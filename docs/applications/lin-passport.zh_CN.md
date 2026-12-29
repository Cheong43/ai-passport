<p align="right">
  <a href="lin-passport.md">English</a> · <strong>简体中文</strong>
</p>

# Lin Passport（个人应用）

Lin Passport 是主人为 FoloToy AI Passport（ESP32-C3、240×320 屏幕、三个物理按键）
打造的个人应用。它用自己设计的页面替代了硬件测试 demo，BSP 驱动保持不变。
应用位于 `feature/personal-passport` 分支。

| 页面 | 内容 | 操作 |
| --- | --- | --- |
| **工牌** | 米色身份卡：姓名首字母头像、姓名、GitHub 账号、头衔、工号，以及指向 GitHub 主页的二维码。 | OK 短按：放大二维码。OK 长按：卡片 → 大二维码 → 详情。 |
| **GitHub 习惯** | 最近 53 周的贡献点图（分上下两个半年块显示）、最近 12 周的大格视图，以及统计视图（总数、活跃天数、最长/当前连续、最忙的一天）。 | OK 短按：从局域网代理同步。OK 长按：全年 → 近 12 周 → 统计。 |
| **AI 录音机** | 随状态变色的会话圆球（离线 / 连接中 / 聆听 / 思考 / 播报 / 错误）、网络与网关状态、会话计时和麦克风电平。把 16 kHz PCM 送到本地 AI 网关并播放回复。 | OK 短按：开始、暂停或继续麦克风。OK 长按：结束会话。 |

上/下键在三个页面间切换（循环），每个页面各自记住当前视图。电量计可用时状态栏显示
电量百分比，不可用时隐藏。

## 首次配置

1. 构建并烧录固件（见下文）。首次开机时设备会开启一个名为 `LinPassport-XXXX`
   的开放 Wi-Fi，并显示配置提示。
2. 用手机或电脑连接该网络，打开 `http://192.168.4.1`。
3. 填写：
   - 2.4 GHz Wi-Fi 名称和密码；
   - 本地网关启动时打印的录音网关地址，例如
     `ws://192.168.1.20:8788/passport?token=<设备令牌>`；
   - 贡献图代理地址，例如 `http://192.168.1.20:8790/heatmap.json`。
4. 提交。设备会在配置网络仍然开启的情况下用填写的凭据连接 Wi-Fi；只有连接成功
   才写入 NVS。失败则保留原来的设置并再次显示表单。

当已保存的 Wi-Fi 多次无法连接时，设备会回到配置网络，无需重新烧录即可重新配置。

## 电脑侧

### 贡献图代理

设备没有 PSRAM，内部 RAM 要留给 LVGL、音频和录音 WebSocket，因此不直接与
GitHub 协商 TLS。一个只依赖标准库的 Python 代理通过已登录的 `gh` 命令读取贡献日历，
并以紧凑 JSON 通过局域网 HTTP 提供给设备：

```bash
gh auth login          # 只需一次，使用要显示贡献图的 GitHub 账号
python3 tools/github_heatmap_proxy.py --user Cheong43 --port 8790
```

代理会打印需要填写到设备上的地址。它缓存日历五分钟，自身不保存任何令牌。设备把
最新记录缓存在 NVS 中，因此断电后贡献图仍然保留，离线时显示上次同步的结果。

### 录音网关

录音机遵循主人本地网关的 `/passport` WebSocket 协议（`moss-i-test` 项目中的
`passport-protocol.js`）：网关与上游模型协商 16 kHz PCM16 单声道并推送
`media.configured`；只有在收到它之后，设备才在麦克风开启时以 640 字节（20 ms）帧
上传音频，用 `mic_state` 开关麦克风，并在关闭套接字前先用 `session.close` 结束会话。
下行二进制 PCM 通过一个约 400 ms 的环形缓冲播放；收到 `response.interrupted`
和 `response.audio.stop` 时清空缓冲。

## 数据与持久化

所有记录保存在 NVS 命名空间 `pp_app` 中，均为带版本号和 CRC 校验的记录
（`pp_blob`）：

| 键 | 内容 | 默认值 |
| --- | --- | --- |
| `profile` | 姓名、GitHub 账号、头衔、工号、二维码文本 | Zhichang Lin / `Cheong43` / `GH-13105267` / `https://github.com/Cheong43` |
| `heatmap` | 最多 53 周的每日贡献数、起始日期、同步时间 | 空，首次同步后生成 |
| `netcfg` | Wi-Fi 凭据、网关地址、代理地址 | 空（开启配置网络） |

从 `0x0` 烧录合并镜像可能重置 NVS；需要保留设置时请使用分段 `idf.py flash`
（见[固件布局策略](../development/engineering/firmware-layout.zh_CN.md#烧录与已存数据)）。

## 架构

```text
main/main.c            应用任务：导航、会话副作用、所有 LVGL 更新
main/pp_nav.[ch]       页面/视图导航规则（纯 C，有主机测试）
main/pp_session.[ch]   录音会话状态机与副作用（纯 C）
main/pp_heatmap.[ch]   贡献图记录解析、日期计算、统计、格子布局（纯 C）
main/pp_pcm.[ch]       播放环形缓冲与 RMS 电平（纯 C）
main/pp_blob.[ch]      NVS 记录的 CRC 封装格式（纯 C）
main/pp_profile.[ch]   工牌资料与默认值（纯 C）
main/pp_netcfg.[ch]    配置表单解析与地址校验（纯 C）
main/pp_store.[ch]     三类记录的 NVS 读写
main/pp_net.[ch]       Wi-Fi STA、配置 SoftAP 与 HTTP 配置页
main/pp_heatmap_sync.[ch]  通过 HTTP 拉取代理记录并写入 NVS
main/pp_gateway.[ch]   WebSocket 客户端：事件解析、PCM 上/下行
main/pp_audio.[ch]     基于 bsp_audio 的麦克风与播放任务
main/pp_qr.[ch]        二维码 → 1 位索引色 LVGL 图像
main/pp_ui.[ch]        LVGL 页面：工牌、习惯、录音、配置提示层
main/third_party/qrcodegen  Nayuki 二维码编码器（MIT，v1.8.0 原样）
components/bsp         板级支持包，未修改
```

按键、Wi-Fi、WebSocket 和同步回调只向应用任务投递消息；LVGL 只在
`bsp_lvgl_lock()` 保护下访问。音频任务和 WebSocket 客户端运行在各自的任务中。
`sdkconfig.defaults` 关闭了蓝牙，把内部 RAM 留给 Wi-Fi、LVGL 和音频。

## 构建、测试、烧录

```bash
source <esp-idf-v5.5.3>/export.sh
./tools/validate.sh --static     # 仓库检查 + 主机测试（test_pp_*.c）
./tools/validate.sh --firmware   # 生成并校验合并镜像 build/FoloToy-AI-Passport-full.bin
./tools/validate.sh              # 完整门禁
```

主机测试回放网关事件序列、解析真实代理记录、核对连续统计和布局坐标、演练环形
缓冲、封装并破坏 NVS 记录、校验配置表单输入。空白设备或有意整体刷新时，把校验
通过的合并镜像烧录到 `0x0`。

## 真机验收清单

- [ ] 工牌：卡片显示姓名、账号、工号和可扫描的二维码；OK 短按在卡片与大二维码间
      切换；OK 长按显示详情视图。
- [ ] 习惯：缓存或同步后的贡献图以两个半年块加月份标签显示；OK 长按切换到近 12 周
      大格视图和统计视图；OK 短按同步并显示 "Updated"；断电重启后贡献图仍在。
- [ ] 配置：出现 `LinPassport-XXXX` 网络，`http://192.168.4.1` 可打开表单，错误密码
      被拒绝，正确密码被保存。
- [ ] 录音：网关运行时 OK 短按建立连接，圆球变为青色（聆听），说话被转写并回答，
      回复正常播放，OK 长按结束会话（回到 "Offline"）。
- [ ] 状态栏电量与电量计一致；没有重启循环或看门狗日志。

## 已知限制（首个切片）

- 界面文字为英文；内置 Montserrat 字体不含中文字形。
- 工牌资料需通过修改默认值重新编译，暂无设备端编辑功能。
- 没有硬件 AEC：播报时扬声器声音可能被麦克风拾取；OK 短按可在播报时静音麦克风。
- 贡献图代理需在局域网运行；设备不直接与 GitHub 建立 HTTPS 连接。
- 本切片不包含深睡/浅睡。
