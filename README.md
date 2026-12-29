# FASE (FPGA-Assisted Syscall Emulation) for RV64 ISA

(Working in Progress)

在FPGA上运行用户模式模拟

- 基于RV64GC指令集
- 仅在FPGA上运行核心与内存等部分硬件，无任何外设
- 直接加载Linux ELF可执行文件
- ecall与exception通过串口代理到主机处理

## 软件构建

### 依赖：

- Linux内核版本：**5.15.\*** *（不同的内核版本可能导致主机系统调用接口不同，详细的版本支持信息还需测试）*
- 宿主编译工具与内核头文件：**gcc, clang++-18, cmake, linux-headers**，需支持 C++20
- RV交叉编译工具：**riscv64-linux-gnu-gcc**


### 编译：

首次配置时，宿主模拟器默认从 `PATH` 查找 `clang++-18`，忽略环境变量 `CXX`。若安装在其他位置，请在配置前设置 `VUL_CXX`，例如 `export VUL_CXX="/opt/LLVM 18/bin/clang++"`。

**`VUL_CXX` 仅用于指定 Clang++ 18 的路径，不应换用其他编译器或版本。** 请填写单个可执行文件的路径，建议使用绝对路径，可包含空格，请勿附加编译选项。未设置或留空时使用默认值。找不到指定的编译器时配置失败。

CMake 优先采用显式指定的 `-DCMAKE_CXX_COMPILER` 或已有构建目录中缓存的编译器。修改 `VUL_CXX` 后请使用新的构建目录。RV64 示例仍由交叉编译器构建，可在配置前设置 `CROSS_COMPILE` 修改默认前缀 `riscv64-linux-gnu-`。

```bash
mkdir build
cd build
cmake ..
make -j16
```

### 编译后的内容：

- **build/fase-rv64**: 模拟器的可执行文件
- **build/conf/default.ini**: 默认配置文件，可通过命令行参数-c重新指定
- **build/example/\***: 用于测试的RV64GC可执行文件与相关数据文件

## 硬件构建

详细的硬件集成方法请前往**hardware/chisel**目录查看

### 依赖：

- chisel3

### 生成verilog：

```bash
cd hardware/chisel
sbt run
```

## 目前的内容

软件特性支持：

- 中断处理支持：ECALL，PageFault
- Linux系统调用支持：文件IO，虚拟内存，mmap，多线程，futex
- RV64GC 用户态 ELF 装载和多核软件模拟，示例包含线程同步、多进程与共享内存

通讯物理层：

- 串口
- PCIE-XDMA（暂未实现）


## 软件模拟测试

```bash
cd build
./fase-rv64 sim -w example/helloworld.riscv
```
成功运行程序，输出程序运行过程中的系统调用记录与HelloWorld字样，则构建成功

### 多核模拟与回归测试

在 FASE 项目根目录执行以下命令。回归脚本需要 Python 3.8 或更新版本，自动构建模拟器和 RV64 示例，全程使用 `sim` 后端，无需连接 FPGA。

**开发中每次修改后运行 `lite`，每个版本提交前运行 `full`。**

```bash
bash regression.sh
bash regression.sh full
```

默认的 `lite` 运行全部示例，用短输入检查线程和进程调度、原子操作、互斥锁、futex、浮点计算、页表和共享映射。`full` 包含 `lite`，另加长时间竞争、跨页数据和多种核数、页表、ASID 组合。各用例的配置和日志保存在 `build/regression/`，详见[回归测试说明](regression/README.md)。

手动运行四核示例时，可在默认配置之后叠加一份配置文件。以下命令启动六个工作线程，每个线程执行 128 轮原子操作。

```bash
cd build
printf '[root]\ncore_num=4\nmemory_size_mb=64\n' > smp.ini
./fase-rv64 sim -c conf/default.ini -c smp.ini -w example/smp_atomic.riscv 6 128
```

检查输出中的 `PASS atomic` 和 `UTick per Core`，确认四个核心均参与执行。

## 软硬件协同测试

```bash
cd build
./fase-rv64 test1 -s /dev/ttyUSB0
```

其中-s参数为连接硬件控制器的串口设备，test1为测试项1，共有test1至test6六项，全部通过则硬件构建成功。

## 运行FASE

检查配置文件**build/conf/default.ini**:

- **baudrate**：串口波特率，务必与硬件控制器chisel代码中的一致

- **core_num**：FPGA上的RV64核心数量
- **memory_size_mb**：FPGA上核心可用的物理内存大小
- **memory_base_addr_hex**：FPGA上核心可用的物理内存基址
- **vm_is_sv48**：软件是否使用SV48页表，为0则使用SV39页表
- **hard_fp**：软件是否需要处理浮点寄存器
- **using_asid**：软件是否启用ASID机制
- **flush_tlb_all**：软件是否在所有需要刷新TLB的时候均刷新整个TLB

- **ld_path**：软件寻找RV64动态链接库的绝对路径

```bash
cd build
./fase-rv64 serial -s /dev/ttyUSB0 -w example/helloworld.riscv
./fase-rv64 serial -s /dev/ttyUSB0 -e ENV1=123 -e ENV2=abc -w example/helloworld.riscv
```

## VUL 预制件联调

从本项目根目录运行 `python3 -B fasevul/test/run.py lite` 检查双核系统，或运行 `python3 -B fasevul/test/run.py full` 增加单核、Sv48 和归档包测试。需要同一主项目下的 VUL 工具链和 rvcorevul 子项目。详见[接口与启动说明](fasevul/README.md)。


## 感谢

使用/包含的项目：
- Easylogging++: [abumq/easyloggingpp](https://github.com/abumq/easyloggingpp)
- ELFIO: [serge1/ELFIO](https://github.com/serge1/ELFIO)




