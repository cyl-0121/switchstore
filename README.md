# SwitchShop —— Switch 硬破应用商店

一个自己给自己写开关的 **Nintendo Switch homebrew 应用商店**：在 Switch 上直接浏览、下载、安装
自制软件和开源游戏，不用再开电脑拷贝 `.nro`。

界面全部用软件渲染（libnx framebuffer），中文字库是编译进 `.nro` 的点阵字体，
所以运行时不需要任何图片、字体或配置文件，**一个 `.nro` 文件就是完整的商店**。

```
┌──────────────────────────────────────────────────────────────┐
│ SwitchShop                              网络正常  空闲 118 GB│
│ 硬破应用商店 v1.0.0                        SwitchShop 社群商店 │
├──────────────────────────────────────────────────────────────┤
│ [全部] [游戏] [工具] [模拟器] [系统] [主题] [其他]           │
├──────────────────────────────────────────────────────────────┤
│ ▎┌────┐  ftpd                                    已安装      │
│  │ F  │  mtheall  v3.1.0  1.2 MB                            │
│  │    │  轻量 FTP 服务器，用电脑直接管理 Switch 内存卡        │
│  └────┘                                                     │
│  ┌────┐  OpenBOR                                  未安装      │
│  │ O  │  OpenBOR Team  v4.0  5.4 MB                          │
│  │    │  横版格斗游戏引擎                                     │
│  └────┘                                                     │
├──────────────────────────────────────────────────────────────┤
│  A 选择   B 返回   X 详情   Y 刷新   + 设置                  │
└──────────────────────────────────────────────────────────────┘
```

---

## 1. 它是什么

| 你想要的 | 本项目的做法 |
|---|---|
| 在 Switch 上直接下游戏 | 商店列表 → 详情 → 一键下载到 `sdmc:/switch/<应用>/` |
| 中文界面不糊 | 内嵌 16×16 宋体点阵字库（GB2312 一级汉字 + 符号区，4606 字），任意分辨率下都是像素级清晰 |
| 网速慢、断线 | libcurl 下载 + 超时/低速保护，失败可重试；支持多任务排队 |
| 商店内容自己说了算 | 商店源就是一个 `catalog.json`，可以放在 GitHub Pages，也可以放在自己电脑上 |
| 不用装一堆依赖 | 只需要 devkitPro（`switch-dev` + `switch-curl`），没有 SDL / 没有 freetype |

## 2. 三步跑起来

### 第 1 步：拿到 `switchshop.nro`

**方式 A（推荐，零环境）**：把仓库推到 GitHub，Actions 会自动编译，在
`Actions → Build SwitchShop NRO → Artifacts` 里下载 `switchshop-nro` 压缩包，
解压得到 `switchshop.nro`（约 940 KB，其中 830 KB 是内嵌中文字库）。

**方式 B（本地编译）**：装好 devkitPro 后：

```bash
pacman -S switch-dev switch-curl
make -j$(nproc)          # 产物：switchshop.nro
```

Windows 用户可直接跑 `build.ps1`（会自动检查环境并调用 make）。

### 第 2 步：拷进 SD 卡

```
SD 卡根目录/
└── switch/
    └── switchshop/
        └── switchshop.nro      ← 放这里
```

### 第 3 步：在 Switch 上运行

1. 注入 Hekate / 进 Atmosphere，打开 **HB Menu（自制软件菜单）**；
2. 找到 **SwitchShop** 图标，A 键启动；
3. 首次启动会自动载入**内置演示商店**（4 个真实开源应用），随后从你的商店源
   （默认是项目仓库里的社区索引，**472 个应用**）拉取完整列表。
   底栏会显示「演示模式」说明当前还没连上商店源。

> 详细图文步骤、排错手册见 [教程-完整安装与使用.md](教程-完整安装与使用.md)。

---

## 3. 配置商店源（关键一步）

商店源是一个 JSON 文件，商店只知道它的 URL。修改：

```
SD 卡/switch/switchshop/config.json
```

```json
{
  "catalog_url": "http://192.168.1.10:8000/catalog.json",
  "sort": "name",
  "version": 1
}
```

三种常见玩法：

| 方案 | catalog_url | 适合 |
|---|---|---|
| 电脑当服务器 | `http://<电脑局域网IP>:8000/catalog.json` | 局域网内、随时增删应用 |
| GitHub Pages | `https://<用户名>.github.io/<仓库>/catalog.json` | 分享给别人、长期可用 |
| 任意静态托管 | `https://你的域名/catalog.json` | 有自己的服务器 |

改完保存，Switch 上重新进商店即可。

### 用电脑开一个商店服务器（30 秒）

```powershell
# 1. 把 .nro 文件放进 server/data/apps/<应用id>/ 目录
# 2. 自动生成 catalog.json（读取 meta.json 补充描述）
powershell -ExecutionPolicy Bypass -File server\make-catalog.ps1

# 3. 启动服务器（会打印 Switch 上该填的地址）
powershell -ExecutionPolicy Bypass -File server\serve-shop.ps1 -Port 8000
```

`serve-shop.ps1` 是一个不依赖任何组件的 HTTP 服务器（TcpListener 实现），
不需要管理员权限，也不需要装 IIS / Python / Node。

> 更多托管方式、`meta.json` 字段说明见 [教程-自建商店源.md](教程-自建商店源.md)。

---

## 4. catalog.json 格式

```json
{
  "shop": "我的商店",
  "version": 1,
  "updated": "2026-11-27",
  "apps": [
    {
      "id": "ftpd",
      "name": "ftpd",
      "author": "mtheall",
      "version": "3.1.0",
      "category": "tool",
      "desc": "轻量 FTP 服务器……",
      "size": 1264592,
      "url": "apps/ftpd/ftpd.nro",
      "filename": "ftpd.nro",
      "homepage": "https://github.com/mtheall/ftpd"
    }
  ]
}
```

| 字段 | 必填 | 说明 |
|---|---|---|
| `id` | ✅ | 唯一标识，同时用作下载目录名，建议只用小写字母数字和 `-` |
| `name` | ✅ | 显示名称 |
| `url` | ✅ | 下载地址。**可以是相对路径**（相对 catalog.json 所在目录），也可以是完整 `http(s)://` 地址 |
| `filename` | | 保存到 SD 卡的文件名，默认 `<id>.nro` |
| `category` | | `game` / `tool` / `emulator` / `system` / `theme` / `other`，默认 `other` |
| `size` | | 字节数，用于显示和进度百分比；填 `0` 也能正常下载 |
| `author` `version` `desc` `homepage` | | 展示用 |

下载完成后文件位于 `sdmc:/switch/<id>/<filename>`，重启 HB Menu 就能看到并运行。

---

## 5. 按键与操作

| 页面 | 按键 | 功能 |
|---|---|---|
| 列表 | ↑ / ↓ 或 **左摇杆上下** | 上下选择（按住连续滚动） |
| 列表 | ← / → 或 L / R | 切换分类 |
| 列表 | **ZL / ZR** | 快速翻页（一次 6 条） |
| 列表 | **A** | 打开应用详情 |
| 列表 | **X** | 直接开始下载 / 取消下载 |
| 列表 | **Y** | 刷新商店索引 |
| 列表 | **+** | 打开设置 |
| 列表 | **-** | 打开下载管理 |
| 列表 | **B** | 退出商店（回到 HB Menu） |
| 详情 | **A** | 开始下载 / 取消 |
| 详情 | **B** | 返回列表 |
| 下载管理 | **Y** | 清除已完成任务 |
| 设置 | ↑ / ↓ 选择，**A** 修改 | 排序方式、重新扫描、清理任务 |
| 任意页面 | **触摸屏** | 点分类、点条目直接进详情、点底栏的「刷新」「设置」按钮 |

摇杆用 33% 死区，推住方向和按住十字键都会连续滚动，不会一格一格点。

设置页里的「排序方式」支持按名称 / 大小 / 分类排序；「重新扫描已安装」
用于手动刷新哪些应用已经装在卡上。

---

## 6. 目录结构

```
.
├── Makefile                  devkitPro 标准构建脚本
├── icon.jpg                  应用图标（工具生成）
├── build.ps1                 Windows 一键构建
├── source/
│   ├── main.cpp              入口：初始化 + 主循环
│   ├── shop.hpp              公共类型与全局状态
│   ├── gfx.cpp               软件渲染器 + 点阵字体渲染
│   ├── json.cpp              极简 JSON 解析器（无异常）
│   ├── net.cpp               libcurl 封装（内存下载 / 文件下载）
│   ├── shop.cpp              商店索引、配置、SD 卡扫描、下载线程
│   ├── ui.cpp                四个页面 + 输入处理
│   ├── font_cjk.h            4606 字 16×16 点阵（工具生成）
│   └── font_ascii.h          95 字 8×16 点阵（工具生成）
├── tools/
│   ├── gen-font.ps1          用系统宋体生成中文点阵字库
│   ├── make-icon.ps1         生成 icon.jpg
│   ├── check-cpp.js          源码结构自检
│   └── check-text.js         检查 UI 中文是否全部有字形
├── server/
│   ├── serve-shop.ps1        局域网商店服务器（零依赖）
│   ├── make-catalog.ps1      扫描 nro 目录生成 catalog.json
│   └── data/
│       ├── catalog.json      示例商店索引
│       └── apps/             放 .nro 的地方（按应用分目录）
└── .github/workflows/build.yml  GitHub Actions 自动编译
```

---

## 7. 自己改界面 / 加功能

- **改文字**：直接改 `source/ui.cpp` 里的中文字符串，注意字符必须在字库里，
  改完跑 `node tools/check-text.js` 检查（缺字会报具体是哪个字）。
- **扩展字符集**：改 `tools/gen-font.ps1` 里的 GBK 区位范围（默认符号区 `0xA1-0xA9`
  \+ 一级汉字 `0xB0-0xD7`），重新生成 `font_cjk.h` 即可。
- **换配色**：`source/gfx.cpp` 顶部的 `COLOR_*` 常量。
- **加字段**：`catalog.json` 加字段 → `source/shop.cpp` 的 `ParseCatalogue()` 里读出来
  → `ui.cpp` 里显示。

编译一次即可验证：`make -j`。

---

## 8. 常见问题

**Q：启动后显示「获取商店索引失败」？**
A：99% 是 `catalog_url` 没配或配错。先在电脑浏览器里打开这个 URL，
能直接看到 JSON 才说明地址对的。

**Q：下载没反应 / 一直 0%？**
A：Switch 和服务器不在同一网段、电脑防火墙拦截了 8000 端口，或 URL 用了
`localhost`（Switch 上的 localhost 指它自己）。用 `serve-shop.ps1` 打印的
`http://192.168.x.x:8000/...` 地址。

**Q：中文显示成方框？**
A：那个字不在 GB2312 一级字库里。跑 `node tools/check-text.js` 能看到具体缺哪个字，
按第 7 节扩展字库。

**Q：下载完的游戏在哪？**
A：`sdmc:/switch/<应用id>/<文件名>.nro`。重启 HB Menu（或退出到主菜单再进）
就能刷新列表看到。

**Q：`make` 报 curl 相关错误？**
A：缺 `switch-curl` 包：`pacman -S switch-curl`。

---

## 9. 关于版权（务必阅读）

本项目**只是一个下载器**：它不内置、不托管、不分发任何游戏内容，
商店里有什么完全取决于你配置的 `catalog.json`。

请只添加：

- 开源软件 / 开源游戏（GitHub 上以 GPL/MIT 等许可发布的项目）；
- 你自己写的 homebrew；
- 你有权分发的其它内容。

**不要**用它分发商业游戏、游戏 ROM 或任何侵犯版权的内容。硬破本身涉及
保修与法律风险，请自行确认所在地区的相关规定，风险自负。

---

## 10. 许可

MIT License，见 [LICENSE](LICENSE)。点阵字库由 Windows 系统宋体渲染生成，
仅随本项目用于界面显示。
