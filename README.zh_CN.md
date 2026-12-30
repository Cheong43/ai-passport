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
| **习惯打卡** | 一个习惯的本地打卡热力图（53 周，今天带描边）、近 12 周大格视图与连续/目标统计；打卡记录保存在 NVS，断电不丢。 |
| **AI 录音机** | 通过 WebSocket 把麦克风音频（16 kHz PCM16）送到本地 AI 网关，播放回复并显示会话状态。 |

Wi-Fi、录音网关地址和习惯名称/目标在首次开机时通过设备自身的配置页
（`http://192.168.4.1`）填写。有 Wi-Fi 时设备用网络时间校准日期；离线时靠内部
时钟计时，断电后把日期标记为推定值。

- [应用指南与真机验收清单](/docs/applications/lin-passport.zh_CN.md)
- [环境搭建](/docs/development/engineering/environment-setup.zh_CN.md)
- [构建与测试](/docs/development/engineering/build-and-test.zh_CN.md)
- [硬件指南](/docs/hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.zh_CN.md)

```bash
source <esp-idf-v5.5.3>/export.sh
./tools/validate.sh                 # 仓库检查、主机测试、校验合并镜像
```

`components/bsp` 下的板级支持包与上游保持一致；应用代码和测试位于 `main/` 与 `tests/`。
