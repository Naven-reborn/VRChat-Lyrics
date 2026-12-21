<div align="center">

<img src="assets/VL.png" width="88" alt="VRChat Lyrics">

# VRChat Lyrics

把正在听的歌、歌词和状态同步到 VRChat。

**Windows · C++20 · ImGui · 简体中文 / 繁體中文 / English**

[下载与发布记录](https://github.com/Naven-reborn/VRChat-Lyrics/releases) · [反馈问题](https://github.com/Naven-reborn/VRChat-Lyrics/issues)

</div>

## 功能

| 功能 | 内容 |
| --- | --- |
| 歌词同步 | 识别网易云、Spotify、YouTube Music；支持翻译和播放进度 |
| Chatbox | OSC 发送、暂停时继续发送、实时预览、可视化格式编辑 |
| 音频中继 | 捕获网易云音频，通过 VB-Cable 接入 VRChat 麦克风 |
| Bilibili | BV / AV / 分享链接解析，分集、清晰度、主备线路选择 |
| 直播解析 | Bilibili 直播间链接，HLS / FLV 地址及备用线路 |
| B 站账号 | 扫码登录，按账号权限解析更高画质，直播可获取原画；凭据加密保存在本机 |
| 模型歌词 | 通过 OSC 头像参数把歌词发给模型上的歌词特效（[World Lyrics](https://github.com/Naven-reborn/Assets-WorldLyrics)） |
| 状态中心 | 自定义状态、AFK 自动检测、前台应用展示 |
| 外观与动效 | 深色、浅色、毛玻璃主题；歌词换行、按钮回弹、旋转封面、RGB 故障标题 |
| 后台运行 | 系统托盘、关闭窗口后继续运行 |

## v3.6

新增 **模型歌词**：把歌词通过 OSC 头像参数发给模型上的歌词特效。配合 [World Lyrics](https://github.com/Naven-reborn/Assets-WorldLyrics) 使用，歌词会一句句落在你眼前的世界里。

- 设置 → **模型歌词**：开启 **发送到模型** 即可；**快速协议** 每次同步发送 5 个字，快歌和 rap 也跟得上（旧版歌词特效请关闭）。
- 有翻译的歌会同时发送原文和翻译。
- 可调整每个包的间隔和时间微调，下方显示当前发送到第几句。
- 网易云翻译歌词改为按时间就近匹配，修复部分歌曲翻译缺失。
- 修复 B 站 2026 年 8 月调整登录接口后，手机确认登录却提示“没有收到有效的登录凭据”的问题；画质降级提示会直接说明原因（单文件上限 / 大会员 / 需要登录）。

v3.5 加入了 Bilibili 扫码登录：登录后按账号权限解析视频和直播，登录凭据加密保存在本机。

- 视频页顶部新增 B 站账号卡片，用哔哩哔哩 App 扫码即可登录，显示头像、昵称、等级和大会员状态。
- 登录后“自动”清晰度请求账号可用的最高画质，直播可获取原画 / 蓝光。
- 登录凭据使用 AES-256-GCM 加密，密钥由 Windows 账户保护；Cookie 只发送给 B 站接口。
- 视频页新增“读取剪贴板”按钮，粘贴分享文本更方便。
- 修复媒体会话初始化失败后，退出程序可能崩溃的问题。

历史更新见 [GitHub Releases](https://github.com/Naven-reborn/VRChat-Lyrics/releases)。

## 开始使用

1. 从 [Releases](https://github.com/Naven-reborn/VRChat-Lyrics/releases) 下载程序，或自行编译 `vrc-lyrics-3.6.exe`。
2. 在 VRChat 中开启 **Action Menu → Options → OSC → Enabled**。
3. 打开网易云、Spotify 或 YouTube Music 播放歌曲。
4. 启动程序，确认曲目已识别，点击 **开始发送歌词**。

网易云推荐安装 [BetterNCM](https://github.com/std-microblock/BetterNCM-Installer) 和 [inflink-rs](https://github.com/apoint123/inflink-rs)，通过曲目 ID 匹配歌词。Spotify 和 YouTube Music 使用 LRCLib 匹配。

### 调整发送格式

歌词页右下角点击 **调整格式**，直接进入设置中的格式构建器。可调整字段顺序、显示项目、分隔符以及单行 / 两行布局。

### 音频中继

1. 进入 **音频** 页，安装 VB-Cable。
2. 输出设备选择 **CABLE Input**，点击 **启动中继**。
3. VRChat 麦克风选择 **CABLE Output**。
4. 在 VRChat 的 **Audio & Voice** 中，将 **Voice Processing** 设置为 **None**。

### 视频和直播

1. 在 **视频** 页粘贴 BV / AV 号、Bilibili 视频链接、b23.tv 分享文本或直播间链接。
2. 点击 **解析 / 刷新地址**，加载分集和清晰度选项。
3. 选择分集、画质后再次解析，再选择主线路或备用线路。
4. 点击 **复制播放地址**，粘贴到房间视频播放器。

VRChat 中需开启 **Allow Untrusted URLs**。地址失效时重新解析；结果区会显示实际画质、直播状态和解析错误。

### 登录 B 站账号（可选）

1. 在 **视频** 页顶部点击 **扫码登录**，用哔哩哔哩 App 的“扫一扫”扫描二维码，并在手机上确认。
2. 登录后解析会使用账号权限：清晰度选 **自动** 时请求账号可用的最高画质，直播可获取原画 / 蓝光（未登录时直播最高为超清）。
3. 点击 **退出登录**（需再点一次确认）会删除本地凭据，并通知 B 站注销该登录。

- 登录凭据使用 AES-256-GCM 加密保存在 `%APPDATA%/vrc-lyrics/bilibili-account.dat`，每次保存都使用新的随机密钥，该密钥由 Windows DPAPI 绑定当前 Windows 账户；文件被改动或拷到别的电脑 / 账户都无法解密。`config.json` 不保存任何账号信息。
- Cookie 只发送给 B 站 API，不会发给短链跳转和视频 CDN。
- VRChat 只能播放音视频合一的单个文件。B 站较新的视频，MP4 单文件最高只有 720P，1080P 及以上（包括 1080P+、1080P60、4K 等大会员画质）只提供音视频分离（DASH）版本，登录或开通大会员后也无法作为单个链接播放；部分老视频仍有 1080P 单文件。
- 登录后生成的播放地址带有账号 UID，粘贴到房间后其他人可以看到。

### 主题与动画

在 **设置 → 外观** 中切换深色、浅色和毛玻璃主题，调整毛玻璃不透明度与界面动画。歌词动画可在歌词设置中单独开关。

## 自己编译

准备 **Visual Studio 2022 C++ Build Tools / Visual Studio 2022** 和 **Windows 10/11 SDK**。

```powershell
git clone https://github.com/Naven-reborn/VRChat-Lyrics.git
cd VRChat-Lyrics

git clone --branch docking https://github.com/ocornut/imgui.git deps/imgui
git -C deps/imgui checkout 5a76f2adf1b0403b86a45010121fb32a6bff8680

./build_release.ps1
```

输出：`out/Release/vrc-lyrics-3.6.exe`。也可打开 `vrc-lyrics.sln` 构建。

### 开发验证

```powershell
./build_ui_test.ps1
cd out/qa-build-3.6
./vrc-lyrics-3.6-qa.exe --ui-capture
./vrc-lyrics-3.6-qa.exe --bili-network-check
```

界面检查结果保存在 `captures/`；联网检查结果保存在 `bilibili-network-checks.txt`。

## 配置与结构

正式配置保存在 `%APPDATA%/vrc-lyrics/config.json`，B 站登录凭据单独加密保存在同目录的 `bilibili-account.dat`。界面测试使用独立配置目录。

```text
src/
├── menu/       界面、主题、动效与格式构建器
├── playback/   播放器识别与进度同步
├── lyrics/     网易云 / LRCLib 歌词服务
├── osc/        VRChat Chatbox 通信
├── audio/      音频捕获、中继与设备管理
├── bilibili/   视频、分集、画质与直播解析；扫码登录与加密凭据
├── host/       Win32 窗口、D3D11 与托盘
├── config/     配置读写
└── net/        网络请求
```

## 鸣谢

- [BigAtomikku/VRC-Lyrics](https://github.com/BigAtomikku/VRC-Lyrics)
- [BetterNCM](https://github.com/std-microblock/BetterNCM-Installer) / [inflink-rs](https://github.com/apoint123/inflink-rs)
- [LRCLib](https://lrclib.net/) / [VB-Audio](https://vb-audio.com/Cable/)
- [bilibili_parse_vrchat](https://github.com/wangure0329/bilibili_parse_vrchat) / [yt-dlp](https://github.com/yt-dlp/yt-dlp)
- [Dear ImGui](https://github.com/ocornut/imgui) / [nlohmann/json](https://github.com/nlohmann/json)

## License

代码使用 [GNU General Public License v3.0](LICENSE)。第三方依赖（Dear ImGui、nlohmann/json 等）保留各自原许可；MuseoSans 字体不在本许可范围内。
