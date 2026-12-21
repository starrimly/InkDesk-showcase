<h1 align="center">InkDesk // Kindle Paperwhite 6</h1>
<p align="center"><em>从 Calibre 选书、整理卷号，通过 USB 直接传到 Kindle。</em></p>
<p align="center">
<img alt="platform Windows" src="https://img.shields.io/badge/platform-Windows-40566b?style=flat-square">
<img alt="stack Qt 6" src="https://img.shields.io/badge/stack-Qt%206-52665e?style=flat-square">
<img alt="license GPLv3" src="https://img.shields.io/badge/license-GPLv3-665c50?style=flat-square">
</p>
<p align="center">简体中文 &nbsp; / &nbsp; <a href="README.en.md">English</a></p>
<p align="center"><a href="#features">功能</a> &nbsp; · &nbsp; <a href="#demo">演示</a> &nbsp; · &nbsp; <a href="#build">构建与测试</a> &nbsp; · &nbsp; <a href="#license">许可</a></p>

<p align="center">
<a href="assets/view-1.png"><img src="assets/view-1.png" width="92%" alt="InkDesk 1"></a>
</p>

<a id="features"></a>

我给 Kindle 传书时，最常做的事是从 Calibre 里挑出几本书，改一改不整齐的书名，再看看哪几本已经在设备上了。InkDesk 把这些操作放在同一个窗口里。连上 **Kindle Paperwhite 6（KPW6）**，就能把选好的书直接通过 USB 传过去。

## 一次传几本书

1. **挑书。** 在「Calibre 主库」按书名、作者或系列找书。看封面时用画廊，核对格式、卷号和在机状态时切到表格。
2. **整理。** 点开一本书，右侧就能改书名、作者、系列和卷号。比如一套小说的文件名各不相同，可以把系列名统一，再按卷号排好。
3. **发送。** 用数据线连接 Kindle，解锁后等侧栏显示已连接。勾选几本书，点「发送选中至 KPW6」。只传当前这本，也可以直接用详情页里的「转换并发送至 KPW6」。
4. **检查结果。** 到「转换与传输」看每个任务的进度。遇到失败项可以单独重试，也可以一次重试所有失败项。

这里的传书走 Windows 的 MTP 文件传输通道，不需要把电子书上传到云端。

## 漫画和 PDF 怎么处理

漫画按卷整理，在「漫源与原档」里选好要读的几卷，可以只在电脑上转换，也可以转换完直接传到 Kindle。PDF 如果本来就适合小屏阅读，可以保留原版。扫描件四周白边太宽时，可以裁掉页边，给正文多留一点显示空间。裁边修改的是页面可见范围，原有的矢量文字仍然保留。

## 书传过去以后

「设备与工具箱」可以刷新在机文件、移除读完的书、安装字体，还能导出一份收藏夹分组清单。「书摘整理」用来整理 Kindle 的摘录文件。想知道最近添了多少书，可以在「实时统计」里看馆藏构成和入库趋势。

[书籍详情与发送入口](assets/view-2.png)

[晨纸统计](assets/view-3.png) · [暮色统计](assets/view-4.png)

Windows 端使用 Qt 6。书库管理依赖本地 Calibre，部分漫画转换会用到 KindleGen，PDF 裁边使用 Python 和 PyMuPDF。设备适配以 KPW6 为主，其他机型的传输表现还需要分别验证。

<a id="demo"></a>

<details>
<summary>演示 · GIF</summary>

![InkDesk · 演示](assets/tour.gif)

*演示用 20 本虚构样书展示选书、编辑和统计。截图时没有接入 Kindle。*

</details>

<a id="build"></a>

## 构建与测试

[src](src) · [tools](tools) · [tests](tests)

在 VS 2022 x64 开发者 PowerShell 里使用 CMake、Ninja 和 Qt 6.6.2 MSVC。将 Qt 路径换成本机目录。首次启动时，选择含有 metadata.db 的 Calibre 书库目录。

~~~powershell
$env:Path = "C:\Qt\6.6.2\msvc2019_64\bin;$env:Path"
.\scripts\build.cmd -DCMAKE_PREFIX_PATH=C:/Qt/6.6.2/msvc2019_64
ctest --test-dir build-release --output-on-failure
~~~

<a id="license"></a>

## 许可

项目源码按 [GNU GPL v3.0](LICENSE)（GPL-3.0-only）发布。分发修改版时，请按许可提供对应源码。第三方组件保留各自的许可。

[安全与隐私](SECURITY.md)
