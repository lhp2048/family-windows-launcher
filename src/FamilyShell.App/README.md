# FamilyShell.App

当前实现为 **Win32 原生宿主**（全屏底层启动台 + 托盘 + 设置对话框），链接 `FamilyShell.Core`。  
HTML 原型仍可在 `../../prototype/index.html` 预览视觉；后续可用 WebView2/WinUI 替换绘制层。

## 构建

用 VS 2022 打开 `../FamilyShell.sln`，选 **Debug|x64** 或 **Release|x64**，生成解决方案。

或：

```powershell
..\..\scripts\build.ps1
```

输出：`src/build/Debug/FamilyShell.App.exe`（或 Release）。
