#!/bin/bash
# 一键：构建 + 打包 + 启动 GGUsage 菜单栏应用（Grok / Cursor & Antigravity 2.0）
set -e
cd "$(dirname "$0")"

export TMPDIR=${TMPDIR:-/tmp/swiftwork}
make app
echo
echo "已启动 GGUsage（菜单栏双 G 图标，纯菜单栏常驻，无 Dock 图标）。"
echo "点击菜单栏图标查看 Grok (Cursor) 与 Antigravity 2.0 用量；⚙️ 进入设置；退出请点面板底部电源键。"
open build/GGUsage.app
