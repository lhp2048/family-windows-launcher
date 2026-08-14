# Family Shell：RapidJSON + C++11 设计说明

**日期：** 2026-08-13  
**状态：** 已确认（实现中）

## 1. 目标

- 用 **RapidJSON** 替换手写 JSON 解析/序列化，避免再出现配置加载失败冲掉 `favorites` 的问题。
- 工程语言标准约束为 **C++11 源码子集**；第三方放在 `3rd-party/`。

## 2. 第三方

- 路径：`family_win_desktop/3rd-party/rapidjson/`（官方仓库，主要使用 `include/rapidjson/`）
- Header-only，不单独建 lib 工程
- `FamilyShell.Core` 增加 include：`..\..\3rd-party\rapidjson\include`

## 3. 代码边界

- 对外 API 不变：`family_shell::json_util::{ParseAppConfig,SerializeAppConfig,Narrow,Widen}`
- 仅重写 `json_util.cpp`；`ConfigStore` / UI 不改业务接口
- 解析：RapidJSON `Document`；序列化：`PrettyWriter`（2 空格缩进）
- 读入前跳过 UTF-8 BOM；未知字段忽略；解析失败不写回空配置（沿用 `configReady_`）

## 4. 语言标准

- **源码**：只使用 C++11 特性（与跨端规范一致）
- **MSVC（VS 2022）**：官方 `/std` 最低为 **c++14**（无 `/std:c++11`），vcxproj 设 `stdcpp14`，源码仍按 C++11 编写
- **CMake**：`CMAKE_CXX_STANDARD 11`

## 5. 验证

- `test_core` JSON roundtrip
- 解决方案 Debug|x64 编译通过
- 启动后 `favorites` 保留，扫描后仍不空
