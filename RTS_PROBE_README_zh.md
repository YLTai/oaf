# OAF-RTS v0.1：原生 GBA 即时存档通信原型

**实验版，不是可用于商业游戏的即时存档功能。** 本次目的是验证 GBA ARM7 ↔ 3DS ARM11 的双向通信、SD 卡读写和测试内存恢复。没有对正常 ROM 注入即时存档代码，也没有处理 CPU/PPU/DMA/音频等完整运行状态。

## 1. 原理

- ARM7 通过 `KEYCNT (0x04000132)` 输出 10 位状态；ARM11 从 `LGY_PAD_CNT (0x1014110A)` 读取。
- ARM11 通过 `PAD_SEL (0x10141110)` 和 `PAD_VAL (0x10141112)` 覆盖 GBA 按键；ARM7 读取 `KEYINPUT (0x04000130)`。
- 低 8 位承载数据，位 8 每字节交替，位 9 区分数据和控制；逐字节确认，独立 TURN/COMMIT 信号避免最后确认丢失。使用有界轮询，不更改 ARM11 IRQ 状态。
- 测试 ROM 在 `0x02000000` 写入 4096 字节确定性测试数据；ARM11 接收并校验，写入 SD，清空自己的缓冲区，再从 SD 读回校验。ARM7 在导出后用反码覆盖原内存，ARM11 回传后 ARM7 对每字节进行核对。
- 只有同时匹配游戏代码 `RTS1` 和偏移 `0xC0` 的 16 字节测试签名 `OAFRTS-PROBE-V1!` 才进入实验分支。该分支强制 BIOS direct boot、无普通存档、禁用金手指和键位映射，测试结束后电源键正常关机，不调用重启返回菜单的 `oafPreboot`。

参考：原始项目 `libn3ds/source/arm11/drivers/lgy_link.s`、`libn3ds/include/arm11/drivers/lgy11.h`；[3dbrew Legacy registers](https://3dbrew.org/wiki/PDN_Registers)；[GBATEK](https://mgba-emu.github.io/gbatek/)。原 `lgy_link.s` 未被更改或调用。

## 2. 编译与使用

### 3DS FIRM（需要你已有的 devkitARM 编译环境）

本包以用户上传源码为基础，已移除根目录旧的 `open_agb_firm.firm`，避免误认其包含新代码。`resources/boot.firm` 和 `resources/luma.firm` 为原项目资源，保持原样，**不是本实验固件，不要用它们替换 SD 卡根目录的 boot.firm。**

在项目根目录，设置 `DEVKITARM`，确认 `firmtool`（或原项目使用的 `firm_builder`）可用。例如：

```sh
make clean
make USE_FIRMTOOL=1 VERS_STRING=v0.0-rts-probe VERS_MAJOR=0 VERS_MINOR=0
```

若使用 `firm_builder`，去掉 `USE_FIRMTOOL=1`。原项目的 Makefile 通过 git 提取版本，但上传的 zip 没有 `.git`，所以显式传入版本号。GitHub Actions 已成功编译并链接 FIRM；具体构建结果见仓库 Actions。

### 测试 ROM

已经生成 `tools/rts-probe/rts_probe.gba`，不需要重新编译。可选重新构建：

```sh
python3 tools/rts-probe/build_probe.py
```

此脚本支持 devkitARM 或 Clang + LLD + llvm-objcopy。ROM 具有标准头部字段及补码校验，但 logo 区留空，仅设计用于修改版 OAF 的 direct boot，不适用于普通 GBA BIOS 启动画面。

### 真机步骤

1. 先备份 SD 卡上的 `.sav`、`boot.firm` 和整个 `3ds/open_agb_firm` 目录。建议使用测试 SD 卡。原 fork 启动时仍会运行原有 `repairBootFirm()`；本次未改动此机制。不要使用重启替换 boot.firm 的路径做实验。
2. 将**自己新编译的** FIRM 命名为 `oaf-rts-probe.firm`，放到 `sd:/luma/payloads/`，保留现有 FIRM；不要覆盖 `boot.firm`。
3. 将 `rts_probe.gba` 复制到 GBA ROM 目录。若存在 `autoboot.txt`，先备份并临时移开，避免直接加载普通游戏。
4. 用 Luma chainloader（通常是按住 START 开机）启动 `oaf-rts-probe.firm`，选中测试 ROM。不要在测试过程中按其他键或合盖。
5. 测试自动开始，预期上屏颜色如下。测试完成后按电源键关机，再读取 SD 卡日志。

| 颜色 | ARM7 状态 |
|---|---|
| 蓝色 | 等待 ARM11 开始 |
| 黄色 | 正在导出测试内存 |
| 青色 | 正在等待并接收恢复数据 |
| 绿色 | ARM7 全部 4096 字节恢复并校验通过 |
| 红色 | 超时、协议错误或数据校验失败 |

颜色仅说明 ARM7 侧状态；完整成功还应确认 `rts_probe.log`。原项目 GPU/帧捕获未作重写，显示异常本身不证明通信失败。新版在下屏 ARM11 控制台独立显示进度、PASS/FAIL、收发字节数、日志写入结果及关机提示，不依赖上屏 GBA 颜色。帧事件已创建不代表画面已成功渲染。

## 3. 诊断结果

位于 `sd:/3ds/open_agb_firm/`：

- `rts_probe.log`：每次测试开始前写 `RUNNING`，结束后尝试写 `PASS` 或 `FAIL`。如果只剩 `RUNNING`，说明未能完成或记录结束状态，不能当作成功。
- `rts_probe.bin`：仅为诊断用的 4096 字节数据，每次成功捕获后覆盖；不属于 `.sav` 或可读档的快照。失败时可能保留旧数据，需结合本次日志判断。

成功日志格式（2026-11-30 用户反馈的真机日志已达到 PASS、COMPLETE、收发各 4096 字节、fs_result=0；上屏颜色未显示，显示链路仍待验证）：

```text
OAF RTS probe v1
status=PASS
stage=COMPLETE
rx=4096/4096
tx=4096/4096
last=0x2ee
mismatch=4096 (4096 means none)
fs_result=0
polls_used=... 
```

失败位置说明：

| stage | 下一步排查 |
|---|---|
| READY | ARM7 是否启动、KEYCNT 镜像是否有效 |
| CAPTURE | ARM11→ARM7 开始信号、数据位及逐字节 ACK |
| TURN | 最后一个导出 ACK、ARM7 清空内存后转向 |
| CAPTURE_VERIFY | 导出数据损坏，mismatch 是首个错误字节偏移 |
| SD_WRITE / SD_READ / SD_VERIFY | ARM9 PXI 文件系统、存储完整性 |
| RESTORE | ARM11→ARM7 数据回传、ACK、SD 操作期间超时 |
| ARM7_VERIFY | 最终 COMMIT 或 ARM7 内存校验 |

请反馈 3DS/2DS 型号、新旧机型、Luma 版本、最后上屏颜色和完整日志。如果日志仍为 RUNNING，记录停留的颜色，正常关机不响应时才考虑长按电源键。由于原 PXI 文件 I/O 仍使用阻塞式调用，有界通信轮询不等于整个固件绝对不会卡住。轮询预算不等同真实时间，真机吞吐率待测。

## 4. 本机测试

```sh
cc -std=c17 -Wall -Wextra -Werror -O2 -pthread -Iinclude \
  tools/rts-probe/test_protocol.c -o /tmp/rts_protocol_test
/tmp/rts_protocol_test
```

已执行：ARM7TDMI 目标 ROM 交叉编译、链接、二进制生成及 ROM 头校验；共享协议十次完整 4096 字节双向文件回读模拟、超时、对端错误和故意字节损坏测试；ARM11 新模块及接入文件的宿主机 C 语法检查。PC 测试模拟寄存器，不代表真实 Legacy 寄存器时序。GitHub Actions 已通过完整 3DS FIRM 构建。2026-11-30 收到一次用户真机 PASS 日志；其他机型、重复测试、吞吐率及显示仍需验证。

## 5. 下一阶段（通过真机测试后）

先增加分块、CRC、准确计时和重试机制，再从 4 KiB 扩展至完整 EWRAM/IWRAM/VRAM。随后验证 ARM7 中断挂钩暂停与恢复 CPU 上下文。只有这些通过后，才在受控游戏中实验完整即时存档，并单独研究 DMA、定时器、只写寄存器、声音和跨重启恢复。

## 修改文件

- `source/arm11/open_agb_firm.c`：测试 ROM 识别、绕开普通存档路径、启动及更新接入；附带检查短 ROM 读取并在错误时关闭文件。
- `source/arm11/rts_probe.c`、`include/arm11/rts_probe.h`：ARM11 实验控制及诊断文件。
- `include/rts_probe_protocol.h`：双方共用协议。
- `tools/rts-probe/`：GBA 测试 ROM 源码、构建脚本、PC 协议测试和已构建 ROM。
