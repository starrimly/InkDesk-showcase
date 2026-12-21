**简体中文** · [English](README.en.md)

![InkDesk · Windows   /   Calibre + Kindle](assets/banner.svg)

# InkDesk

**墨纸书台**把 Calibre 里的书、待转换的漫画和 Kindle 传输队列放在同一个 Windows 窗口里。

![InkDesk · 界面导览](assets/tour.gif)

> 20 本虚构样书，走一遍从浏览到统计的流程。

**查看高清截图**　[书库浏览](assets/view-1.png) · [展开书籍详情](assets/view-2.png) · [查看入库趋势](assets/view-3.png) · [切换暮色主题](assets/view-4.png)

## 核心功能

| 功能 | 能做什么 |
|---|---|
| **书库检索** | 用书名或作者查找，切换画廊和表格，按文字书、漫画或学习资料缩小范围。 |
| **元数据修整** | 在侧边抽屉查看格式、体积和设备状态，调整书名、作者、系列与卷号。批量操作前先备份书库。 |
| **漫画与 PDF** | 从漫画源目录整理原档，选择转换质量。PDF 可保留原版或裁去白边，适配阅读器屏幕。 |
| **传输队列** | 把转换和发送放进队列，查看进度。连接 Paperwhite 6 后在设备工具箱核对文件，再决定是否移除。 |
| **书摘整理** | 从 Kindle 摘录文件整理阅读片段。演示书库与个人书摘分开，分享前检查摘录内容。 |
| **藏书统计** | 查看馆藏构成、每日入库数量、漫画源与任务状态。晨纸与暮色主题都能查看同一组统计。 |

## 从书库到阅读器

1. **找书**　在「Calibre 主库」核对封面和书名。先用一份测试书库，批量修改元数据前备份原库。
2. **整理**　在「漫源与原档」选择漫画，在「转换与传输」跟踪队列。PDF 裁边会调整页面可见区域，保留原始矢量文字。
3. **传书**　通过 USB 接入并解锁 Kindle，在「设备与工具箱」确认目标设备，再试传一本书。当前适配以 Paperwhite 6 为主。

## 没带 Kindle 也能试

在设置中指定 Calibre 书库与程序目录，刷新后打开「实时统计」。核对书籍总数和新增趋势，再回到主库查找其中一本。设备传输需要 Windows 识别 MTP 设备。

## 组件与数据

桌面端使用 C++20、Qt 6 和 SQLite。部分转换需要 Calibre 命令行工具或 KindleGen，PDF 裁边需要 Python 与 PyMuPDF。请自行准备有权使用的工具。分享界面时记得隐藏阅读记录、书摘和书库路径。


### 界面细节

<p align="center">
<a href="assets/view-1.png"><img src="assets/view-1.png" width="48%" alt="书库浏览"></a>
<a href="assets/view-4.png"><img src="assets/view-4.png" width="48%" alt="切换暮色主题"></a>
</p>

---

此预览仅含文档。体验步骤适用于已有开发版的用户，当前不提供下载。

[安全与隐私](SECURITY.md)
