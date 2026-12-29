<p align="right">
  <a href="README.md">English</a> · <strong>简体中文</strong>
</p>

# Lin Passport · FoloToy AI Passport

Lin Passport 是为 [FoloToy AI Passport](https://github.com/FoloToy/ai-passport)
（ESP32-C3、240×320 屏幕、三个按键）打造的个人应用。它用三个重新设计的页面替代了
上游 `main` 分支的硬件测试 demo：

| 页面 | 说明 |
| --- | --- |
| **工牌** | 身份卡：姓名首字母头像、姓名、GitHub 账号、工号，以及指向 GitHub 主页的二维码。 |
| **GitHub 习惯** | 最近 53 周的贡献点图（分两个半年块）、最近 12 周大格视图与连续天数统计，断电不丢。 |
| **AI 录音机** | 通过 WebSocket 把麦克风音频（16 kHz PCM16）送到本地 AI 网关，播放回复并显示会话状态。 |

Wi-Fi、网关和贡献图代理地址在首次开机时通过设备自身的配置页
（`http://192.168.4.1`）填写。

- [应用指南与真机验收清单](/docs/applications/lin-passport.zh_CN.md)
- [环境搭建](/docs/development/engineering/environment-setup.zh_CN.md)
- [构建与测试](/docs/development/engineering/build-and-test.zh_CN.md)
- [硬件指南](/docs/hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.zh_CN.md)

```bash
source <esp-idf-v5.5.3>/export.sh
./tools/validate.sh                 # 仓库检查、主机测试、校验合并镜像
python3 tools/github_heatmap_proxy.py --user Cheong43 --port 8790   # 设备的贡献图数据源
```

`components/bsp` 下的板级支持包与上游保持一致；应用代码和测试位于 `main/` 与 `tests/`。
