# Project progress · 项目进度

[English](../README.md) · [简体中文](../README.zh-CN.md)

Nine of twelve tasks are complete. The formula, JavaScript, and flowchart below describe the same milestone.

12 项任务已完成 9 项。下面用公式、JavaScript 和流程图展示同一份进度。

切换到**分栏**，可以对照查看源码和预览。原生版可以离线显示下面的分数、代码高亮和基础 Mermaid 流程图。

Switch to **Split** to compare the source and preview. The native build renders this fraction, highlighted code, and simple Mermaid flowchart offline.

$$
\frac{9}{12} \times 100\% = 75\%
$$

```javascript
const total = 12
const completed = 9
const progress = Math.round((completed / total) * 100)
console.log(`${progress}%`) // 75%
```

```mermaid
flowchart LR
    A["任务 Tasks · 12"] --> B["已完成 Done · 9"]
    A --> C["待完成 To do · 3"]
```
