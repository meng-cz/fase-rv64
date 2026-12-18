# FaseController 仿真预制件

[FaseController](FaseController/manifest.json) 是 FASE runtime 的 Unix 域套接字服务端。控制器参考 [NulCPUCtrlMP](../hardware/chisel/src/main/scala/NulCtrlMP.scala) 和 [NulCPUBundle](../hardware/chisel/src/main/scala/port.scala) 的控制流程，线上格式采用 [UDSocketAdapter](../src/udsocket/udsocket.cpp) 的 HTP 帧。仅提供 `vulsimgen` 实现，按事务模拟行为，未复现 UART 位时序或 Chisel 状态机的逐拍延迟。

## 快速运行

下列命令从 `fase-rv64` 根目录执行。需要完整的 VUL 主项目、同级的 `rvcorevul` 子项目、Linux、C++20、Python 3.8+ 和 [FASE 的构建依赖](../README.md#软件构建)。

```sh
python3 -B fasevul/test/run.py lite
python3 -B fasevul/test/run.py full
```

脚本构建工具、runtime、客户程序和仿真模型，在临时目录建立套接字，并检查仿真端及 runtime 端的退出状态。已生成对应模型时可加 `--skip-build`。日志位于 `build/fasevul/logs/<用例>/`。

单独运行单核 HelloWorld 时，用下面的命令生成模型并启动两端。

```sh
set -e
python3 -B fasevul/test/build.py --cores 1
cd build
work=$(mktemp -d)
export FASE_SOCKET="$work/controller.sock"
./fasevul/rv1-sv39/sim/Main_O3 &
sim=$!
while [ ! -S "$FASE_SOCKET" ]; do kill -0 "$sim"; sleep 0.01; done
./fase-rv64 uds -s "$FASE_SOCKET" -w example/helloworld.riscv
wait "$sim"
rmdir "$work"
```

每个仿真实例接收一个 runtime 连接。首次执行时等待连接，所有核停在 M 模式且没有完整命令时可阻塞等待输入。使用独立、未占用的套接字路径。服务端接受连接后移除路径，runtime 断开后 `disconnected()` 返回真。

`build.py` 默认构建双核 Sv39 模型。`--sv48` 选择 Sv48，`--archive` 先生成并导入 `.vulcomp` 包，`--models-only` 复用已有生成器和 runtime。运行时的 `root.core_num`、`vm_is_sv48`、`hard_fp` 应与模型一致。测试顶层使用 4 GiB 物理地址空间，稀疏分配实际访问的缓存行。

## 在 VUL 工程中接入

从主项目根目录运行 `build/vulsimgen` 时增加 `-c fase-rv64/fasevul/FaseController` 或 `-C fase-rv64/fasevul`。在工程中例化控制器并连接请求组。完整适配见 [Top.vul](test/Top.vul)。

```cpp
CHILD_INSTANCE(FaseController, controller, PARAM(CORES)=FASE_HARTS, PARAM(SV48)=FASE_SV48);
CONNECT_CR_S(controller, probe, probe);
CONNECT_CR_S(controller, control, control);
CONNECT_CR_S(controller, reg_read, reg_read);
CONNECT_CR_S(controller, reg_write, reg_write);
CONNECT_CR_S(controller, inject, inject);
USE_CHILD_QUERY(controller, disconnected, closed, bool);
```

[公开接口](FaseController/interface.vul) 按核号分组，五个 REQUEST 都使用 `dims=[CORES]`。控制器主动请求，处理器侧提供同名 SERVICE，服务中的 `IDX` 对应 HTP 的 hart ID。

| 请求 | 控制器发出 | 核心返回 | 时序 |
| --- | --- | --- | --- |
| `probe` | 无 | `initialized, priv, busy` | 每拍采样。priv 采用 U=0、S=1、M=3。busy 覆盖已接收未执行的命令及未排空的流水线 |
| `control` | `stop_fetch, ext_itr, flush` | 无 | 每拍更新。停止普通取指时仍须接受注入，外部中断保持到离开 U 模式，flush 表示正在等待先前操作排空 |
| `reg_read` | `enable, index` | `done, value` | 读取逻辑整数寄存器 x0 至 x31。done 为真时数据有效 |
| `reg_write` | `enable, index, value` | `done` | 接收一次 64 位写入。延迟写回期间保持 busy |
| `inject` | `enable, inst, nowait` | `accepted` | 接收一条 32 位 M 模式指令。MRET 的 nowait 为真，控制器等待进入 U 模式即可继续 |

批量请求仅对目标核置 `enable`，其他核不得产生副作用。三个命令端口互斥。未接收的命令会保持原核号、操作和数据重试。已接收的写入或注入须在下一拍可见，或通过 busy 阻止后续操作。核心复位后应处于 M 模式，允许控制器独占 M 模式的取指入口。用户态异常和中断须进入 M 模式，控制器读取机器级 CSR 生成事件。

| 参数 | 默认值 | 用途 |
| --- | --- | --- |
| `CORES` | 1 | 核心数，支持 1 至 128 |
| `SV48` | 0 | satp 模式，0 为 Sv39，1 为 Sv48 |
| `HARD_FP` | 1 | 启用 FS、重定向时清 FCSR，并用 FMV 指令读写编号 32 至 63 的浮点寄存器 |
| `PMP` | 0 | 置 1 时初始化 pmpaddr0 和 pmpcfg0，测试核未实现这两个 CSR |

## 协议和测试范围

- 控制器实现 [HTP](../src/htp.hpp) 中的 21 个 UDS 操作。帧使用小端顺序，响应回显操作码。页传输每帧 4096 字节。串口分块和串口专用调试操作不在 UDS 协议中。
- 地址空间切换、TLB 刷新、指令同步、内存和页操作均通过指令注入完成。控制器保存并恢复所用的临时整数寄存器。寄存器和访存命令应发给已停机或已陷入的核心。
- `NEXT` 返回核号、原因、PC 和参数。ECALL 的参数来自 a7，其他陷阱使用 mtval。所有核心停机时返回核号 255。同时发生的陷阱按核号入队。每核四个 futex 掩码支持在控制器内完成命中的 FUTEX_WAKE。
- 测试工程使用 rvcorevul 原版 `CorePipeline`、`CoherentCache` 和 `SharedL2`。适配层用查询读取 GPR，以单条合成 LD 和专用返回值完成 GPR 写回。其他注入指令由真实流水线执行，代理内存访问经过一致性缓存。测试台的稀疏 RAM 同时提供页表读取和缓存后备存储。
- lite 检查双核 Sv39 下的协议、事务拒绝重试、同拍中断、非法指令、FASE 自带的 test1 至 test5、原子竞争及 futex。full 另用单核归档包运行 HelloWorld，用双核 Sv48 加 ASID 运行浮点模板计算和 fork 写时复制，并测试共享文件映射。两级都检查 RTL 生成器拒绝仅仿真的包。
