# TR 输入法

Windows 上的中文拼音输入法。打字时常用词在前，拼音打完整才出导入的行话，选过的字会自己往前排。

## 能做什么

- 全拼、简拼和模糊音（平翘舌、前后鼻音、n/l）
- 自学习：同一个音里，选过两三次的字会排到没选过的前面
- 词语联想默认关闭，需要时在设置里打开
- 简体和繁体。`v` 后面接着打字母，空格上屏原文
- 可以从搜狗 `.scel` 或文本词库导入词语

## 跑起来

引擎是本机的 Node 服务，默认听 `127.0.0.1:47321`。

```powershell
node --expose-gc --experimental-strip-types ime/broker/broker.mjs
```

需要 Node.js 22 或更新的版本。词库在 `ime/dict/`，个人词和开关在 `%APPDATA%\TRIME\`。

Windows 输入法本体用 Visual Studio 2022 生成工具编译：

```bat
ime\windows\build.cmd
```

编出来的 DLL 要注册到 `InProcServer32` 之后，已经打开的程序要重新打开才会用上新的。

## 检查

不写个人记忆。是、北京、中国必须排第一，你好和我想必须出现在第一页：

```powershell
node --experimental-strip-types ime/broker/broker.mjs --ci
```

推送到 GitHub 后，Actions 会跑同一组检查。

## 目录

| 路径 | 内容 |
| --- | --- |
| `ime/broker` | 调度：收按键、出候选 |
| `ime/engine` | 语言模型、词库索引、解码 |
| `ime/dict` | 词库和 `lm.bin` |
| `ime/windows` | TSF 输入法 DLL 和候选栏 |
| `src` | 设置界面 |
