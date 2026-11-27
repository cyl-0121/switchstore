把要上架的 Switch 自制软件（.nro 文件）按下面的结构放进本目录：

    apps/
      ftpd/
        ftpd.nro
        meta.json          ← 可选，描述名称/作者/分类等
      openbor/
        OpenBOR.nro
        meta.json

然后运行：

    pwsh -File server\make-catalog.ps1

会在 server\data\ 下生成 catalog.json。

再运行：

    pwsh -File server\serve-shop.ps1 -Port 8000

它会打印 Switch 上要填的商店源地址。

------------------------------------------------------------
meta.json 示例（全部字段可选）：

{
  "name": "ftpd",
  "author": "mtheall",
  "version": "3.1.0",
  "category": "tool",
  "desc": "轻量 FTP 服务器，用电脑直接管理 Switch 内存卡。",
  "homepage": "https://github.com/mtheall/ftpd"
}

category 只能填：
  game / tool / emulator / system / theme / other

注意：只上架你有权分发的内容（开源项目请遵守其 LICENSE）。
