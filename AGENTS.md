# FASE-RV64 开发指南

本文适用于 `fase-rv64/`，下列命令从本仓库根目录执行。先读 [README.md](README.md) 了解构建和运行方式，再按 [index.ai.md](index.ai.md) 查找实现。

## 代码入口

FASE 在宿主侧装载 RV64 用户态 ELF，处理系统调用、缺页和线程调度。沿以下路径定位问题。

| 修改对象 | 入口与联动关系 |
| --- | --- |
| 启动、配置、后端 | `src/main.cpp` 解析命令行，`src/launch/launchv2.hpp` 选择软件模拟、串口或 Unix 域套接字（UDS）。配置合并见 `src/configuration.cpp`。 |
| 处理器与指令 | `src/cpu/` 处理解码与执行，`src/cpuv2/atmsmp.cpp` 实现软件多核、TLB、LR/SC 和事件上报。 |
| 系统调用与调度 | 从 `src/sysv2/sysv2.cpp` 的 `SMPSystemV2::run_sim()` 追到具体处理函数。声明见同名头文件，ELF 装载和线程资源继承见 `threadv2.cpp`。 |
| 地址空间 | `src/sysv2/` 下的 `vsegtablev2.cpp`、`pagetablev2.cpp`、`pagememv2.cpp` 分别管理虚拟区间、页表和物理页。修改映射时核对写时复制、共享页回写和 TLB 刷新。 |
| 核控制协议 | `src/cpuv2/cpuinterface2.h` 定义 `CPUGroupInterface`。修改 `src/htp.hpp` 时对照 `cpuinterface2.cpp` 的组帧与取回顺序，检查 `src/serial/`、`src/udsocket/` 和软件后端。 |

## 构建与软件回归

Linux 宿主需要 CMake、C++20、内核头文件和 Python 3.8+。目标示例默认用 `riscv64-linux-gnu-gcc` 静态链接，可在配置时设置工具链前缀 `CROSS_COMPILE`。

```bash
cmake -S . -B build
cmake --build build --parallel 6
(cd build && ./fase-rv64 sim -w example/helloworld.riscv)
```

- CMake 配置时收集 `src/*.cpp` 子树并复制 `conf/` 与 `example/resource/`。新增源文件或更新默认配置后重新配置。编辑源文件，保留 `build/` 给生成产物。
- 省略 `-c` 时，程序从当前工作目录读取 `conf/default.ini`。从其他位置启动时传入配置的完整路径。临时覆盖可依次传入 `-c conf/default.ini -c case.ini`，后读的同名键生效。把 `-w` 放在最后，后续参数全部传给目标程序。查看命令格式可在 `build/` 中无参运行 `./fase-rv64`。
- 按 [回归说明](regression/README.md)，开发修改后运行 `bash regression.sh lite`，版本提交前运行 `bash regression.sh full`。两者自动构建并使用 `sim` 后端，无需 FPGA。资源紧张时可设置 `FASE_REGRESSION_JOBS=2`。
- 新增目标程序时在 `example/CMakeLists.txt` 注册，再在 `regression/run.py` 补齐用例和结果校验。除返回码外，核对目标输出、线程退出状态、等待队列及逐核周期统计。
- 失败时查看 `build/regression/<级别>/<用例>/case.ini` 和 `run.log`。日志开头记录复现目录与命令。共享映射测试会写入传入的文件，复现时用回归脚本重新创建测试数据。

## VUL 联调

[FaseController](fasevul/README.md) 是仿真专用的 UDS 服务端。联调需要完整的 VUL 父仓库、同级 `rvcorevul/` 和允许绑定本地 Unix 套接字的环境。

- 接口和随包分发的文件见 `fasevul/FaseController/interface.vul` 与 `manifest.json`。其 `sim/` 下的 `FaseController.vul` 逐拍驱动端口，`Controller.cpp` 推进命令，`Transport.cpp` 编解码小端帧。
- 修改握手时保持 `IDX` 与 hart ID 对应。拒绝的命令在同一核上保持参数重试，已接收的写入或注入在下一拍可见，或由 `busy` 阻塞后续操作。
- `fasevul/test/build.py` 将核心源码复制到临时工程，接入 `Top.vul` 和 `Main.utb`。运行配置的核数、页表模式和浮点支持应与模型匹配。

```bash
python3 -B fasevul/test/run.py lite
python3 -B fasevul/test/run.py full
```

`lite` 覆盖双核 Sv39 的协议、原子操作和 futex，`full` 增加单核归档包、Sv48、写时复制和共享文件。两级在构建模型时都会验证 RTL 生成器拒绝仿真专用包。
仅在生成器、运行时和对应模型已构建且与源码一致时用 `--skip-build`。日志在 `build/fasevul/logs/<用例>/`。

## 串口与硬件

Chisel 控制器和端口位于 `hardware/chisel/src/main/scala/`。用 `(cd hardware/chisel && sbt run)` 生成 Verilog。
串口联调前核对设备、波特率、核数和内存配置。UDS 联调验证事务行为，UART 位时序和板级行为需单独验证。
