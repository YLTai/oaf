# OAF RTS v0.2 — 可操作的即时存档演示

v0.1 真机报告已通过 4 KiB 双向内存回读；本版本实现独立演示 ROM 的持久化 EWRAM 快速存读档，并保留 v0.1 测试 ROM。

## 使用

1. 从 Actions 下载新固件及 rts_demo.gba，备份 SD 卡原有存档和 boot.firm。
2. 通过 Luma payload 启动新 FIRM，选择 rts_demo.gba（不是 rts_probe.gba）。
3. 下屏 ARM11 控制台显示游戏计数器。A 增加计数器并修改 GBA 内存，X 保存，Y 读取，POWER 退出。
4. 推荐 A 按三次、X 保存、A 再按两次、Y 恢复到 3；关机重启后 Y 应恢复到 3。
5. 再保存一次，确认两个备份文件出现。记录屏幕文字、计数器、是否能关机，以及机型。若屏幕无反馈，查看 sdmc:/3ds/open_agb_firm/rts_demo.log（最近一次状态）。

## 实现

- 完整 256 KiB EWRAM，64 个 4096 字节块，双方 CRC32。每块独立轮询预算及握手。
- 两个交替文件 rts_demo_a.bin / rts_demo_b.bin，位于 sdmc:/3ds/open_agb_firm/；旧有效版本不会被新一次保存直接覆盖。完整写入同步后提交版本头并重读校验。
- 读档前校验整个文件，传输时逐块再次校验。若传输中途失败，演示 ROM 可能部分恢复，要求关机；不能保证任意硬件错误下的原子恢复。
- 文件仅适用于版本 2 演示 ROM，不是商用游戏存档，不读取或覆盖 .sav。
- 受控 ROM 在 IWRAM 使用自身栈，在命令循环的安全位置处理状态；未保存 CPU、IWRAM、VRAM、DMA、定时器、音频或游戏普通存档。
- GPU 画面并不是成功判定依据，以控制台及实测计数器为准。256 KiB 真机耗时、兼容性、跨关机恢复仍待验证。

## 编译

Actions 自动生成两个 ROM 和 FIRM。单独构建演示 ROM：python3 tools/rts-probe/build_probe.py --demo。
