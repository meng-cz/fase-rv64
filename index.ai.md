# FASE-RV64 代码索引

本索引收录 `src/` 下的 runtime 和 `fasevul/` 下的 VUL 仿真预制件及联调工程。

程序从 `main.cpp` 进入，在 `launch/launchv2.hpp` 中根据运行模式选择后端。`sim` 使用 `cpuv2/` 中的多核模拟器执行 `cpu/` 解码的 RV64 指令，`serial` 和 `uds` 分别通过串口和 Unix 域套接字连接目标端。

三条路径共用 `CPUGroupInterface`。`sysv2/` 负责装载 ELF、管理地址空间和调度线程。`SMPSystemV2::run_sim()` 从后端取得事件，处理系统调用和缺页异常，再恢复目标程序执行。批量操作的帧格式见 `htp.hpp`，组帧和取回结果的逻辑见 `cpuv2/cpuinterface2.cpp`。

## fasevul/

- [manifest.json](fasevul/FaseController/manifest.json)、[header.uh](fasevul/FaseController/header.uh) 和 [interface.vul](fasevul/FaseController/interface.vul) 声明仿真包、公共类型范围和五个逐核事务组。
- [FaseController.vul](fasevul/FaseController/sim/FaseController.vul) 每拍批量采样特权级和 busy，驱动取指控制、寄存器读写和指令注入，将已接收命令交给控制器确认。
- [Controller.hpp](fasevul/FaseController/sim/Controller.hpp) 和 [Controller.cpp](fasevul/FaseController/sim/Controller.cpp) 保存每核运行状态、事件队列和待执行步骤。`step`、`accept` 推进事务，`dispatch` 展开 HTP 命令，`event` 生成陷阱返回值或处理命中的 futex 唤醒。
- [Transport.hpp](fasevul/FaseController/sim/Transport.hpp) 和 [Transport.cpp](fasevul/FaseController/sim/Transport.cpp) 实现 `UDSocketAdapter` 的服务端，处理帧分片、批量传输和小端编解码。
- [Top.vul](fasevul/test/Top.vul) 连接 rvcorevul 顺序核和一致性缓存，适配寄存器写回和 M 模式取指。[Main.utb](fasevul/test/Main.utb) 提供稀疏物理内存及同拍中断测试。
- [build.py](fasevul/test/build.py) 暂存核心源码、配置核数和页表模式并构建仿真。[run.py](fasevul/test/run.py) 启动服务端，校验协议和 FASE runtime 的 RV64 工作负载。

## src/common.h

**文件功能** 定义处理器、内存和仿真框架共用的数据类型、地址换算和对象接口。

**主要函数/类型**
- `RawDataT`、`IntDataT`、`FPDataT` 表示寄存器中的原始位、整数和浮点数据，`RAW_DATA_AS` 提供不同位宽的访问视图。
- `addr_to_line_index(...)`、`addr_to_page_index(...)` 按 64 字节缓存行和 4 KiB 页计算索引。`PGFLAG_*` 和 `PTE_*` 分别描述映射属性和页表项标志。
- `SimWorkload` 保存可执行文件、参数、环境变量、栈大小和动态库搜索路径。
- `SimObject` 提供当前周期计算和下一周期更新接口，与 `TraceObject` 一样支持统计和状态转储。

## src/configuration.cpp

**文件功能** 实现 INI 配置文件的解析、合并和按类型读取。

**主要函数**
- `conf::load_ini_file(...)` 识别节名、键值和注释，按当前文件所在目录解析相对路径，递归加载 `#include` 引用的配置。
- `insert_item(...)` 将配置写入对应的节，同名键以后读到的值为准。
- `get_str(...)` 按节名和键名查找字符串，未找到时返回默认值。`get_int(...)` 和 `get_inthex(...)` 均按前缀自动识别进制，`get_float(...)` 读取浮点数。数值转换失败时返回默认值。

## src/configuration.h

**文件功能** 声明 `conf` 命名空间的配置接口和 INI 读取测试入口。

**主要函数**
- `load_ini_file(...)` 将指定文件的配置加载到共享配置表。
- `get_int(...)`、`get_inthex(...)`、`get_float(...)` 和 `get_str(...)` 声明带默认值的整数、浮点数和字符串查询接口。
- `test::test_ini_file()` 提供命令行配置测试入口。

## src/cpu/amo.h

**文件功能** 定义访存宽度和原子内存操作的解码参数。

**主要函数/类型**
- `RV64LSWidth` 区分访存宽度和无符号加载形式。
- `RV64AMOOP5` 枚举 LR、SC、交换、算术和逻辑操作，`RV64AMOParam` 将操作码与宽度组合。
- `perform_amo_op(...)` 声明由内存旧值和源操作数计算待写回值的接口，实现位于 `operation.cpp`。

## src/cpu/cpuinterface.h

**文件功能** 定义单核控制和 CPU 向系统发起请求的抽象接口。当前多核启动路径使用 `cpuv2/cpuinterface2.h`。

**主要函数/类型**
- `CPUInterface` 继承 `SimObject`，通过 `halt()` 停止执行，通过 `redirect(...)` 设置新地址和寄存器上下文。
- `CPUSystemInterface` 提供虚实地址转换、设备访存、系统调用和断点回调。

## src/cpu/csr.h

**文件功能** 定义浮点控制状态寄存器和计数器的 CSR 编号，以及操作指定位域的模板函数。

**主要函数/类型**
- `CSRNumber` 列出 `fflags`、`frm`、`fcsr` 和周期、时间、已执行指令数等计数器的编号。
- `rv64_csrrw(...)`、`rv64_csrrs(...)`、`rv64_csrrc(...)` 分别执行写入、置位和清位，模板参数指定起始位和位宽。

## src/cpu/isa.cpp

**文件功能** 实现 RV64 普通指令与压缩指令的解码，以及寄存器名称与编号之间的转换。

**主要函数**
- `parse_inst_R(...)`、`parse_inst_I(...)` 等按 R、I、S、B、U、J 格式提取寄存器、功能码和立即数。
- `decode_rv64(...)` 根据操作码填充 `RV64InstDecoded`，压缩指令交给 `decode_rv64c(...)` 解析成相同的内部表示。
- `pdec_get_J_target(...)`、`pdec_get_B_target(...)` 从指令编码直接提取跳转和条件分支的相对偏移。
- `ireg_index_of(...)`、`freg_index_of(...)` 按名称查找整数和浮点寄存器编号。
- `test::test_decoder_rv64()` 提供指令解码测试入口。

## src/cpu/isa.h

**文件功能** 定义寄存器布局、指令编码、解码结果和预解码接口。

**主要函数/类型**
- `RVRegArray` 容纳整数和浮点寄存器，`ireg_value_of(...)`、`freg_value_of(...)` 提供按名称访问寄存器的接口。
- `RV64OPCode` 区分指令大类，`RV64InstParam` 保存访存、分支、整数、原子、浮点或 CSR 操作的参数。
- `RV64InstDecoded` 保存 PC、操作码、源和目的寄存器、立即数、标志位及调试文本。
- `isRVC(...)`、`pdec_isJ(...)`、`pdec_isB(...)`、`pdec_isRET(...)` 直接判断指令长度类别和控制流类型。

## src/cpu/isaname.cpp

**文件功能** 将解码后的指令格式化为调试输出。

**主要函数**
- `init_rv64_inst_name_str(...)` 根据操作码和参数选择助记符，拼接 PC、压缩指令前缀、寄存器名和立即数，写入 `debug_name_str`。

## src/cpu/operation.cpp

**文件功能** 实现软件处理器执行指令时使用的运算逻辑。

**主要函数**
- `perform_branch_op_64(...)` 比较两个源操作数，输出条件分支是否成立。
- `perform_int_op_64(...)`、`perform_int_op_32(...)` 分别处理全宽和字宽整数运算，包括移位、乘除和取余。
- `perform_fp_op(...)` 分派浮点算术、比较、分类和类型转换，`perform_fmadd_op(...)` 处理三操作数乘加、乘减及其取负形式。
- `perform_amo_op(...)` 根据原子操作类型和字宽计算内存新值，实际访存由处理器执行。

## src/cpu/operation.h

**文件功能** 声明分支、整数和浮点运算的调用接口。

**主要函数**
- `perform_branch_op_64(...)`、`perform_int_op_64(...)`、`perform_int_op_32(...)` 通过输出指针返回结果，以 `SimError` 报告执行状态。
- `perform_fp_op(...)`、`perform_fmadd_op(...)` 接收浮点操作参数、源数据和浮点控制状态寄存器指针。

## src/cpuv2/atmsmp.cpp

**文件功能** 实现 `sim` 模式的多核 RV64 软件处理器及其共享物理内存。

**主要函数**
- `AtomicSMPCores::next(...)` 检查各核待处理事件，逐周期推进未停机的核，遇到需上报的事件或全部停机时返回。
- `_on_cur_simcore(...)` 完成单核取指、解码、执行、访存和写回，记录异常原因及参数。
- `tlb_key(...)` 将虚拟页号与 ASID 组合为索引，供地址转换和 `flush_tlb_vpgidx(...)` 按页刷新时共用。
- `_page_trans_and_check(...)` 查找 TLB，未命中时按 `vm_is_sv48` 配置遍历 Sv39 或 Sv48 页表，检查访问权限并拼接物理地址。
- `process_frames(...)` 将批量 HTP 请求分派给本地处理器控制、寄存器和物理内存操作，回填读取结果。
- `dump_core(...)` 输出处理器状态，供仿真异常诊断使用。

## src/cpuv2/atmsmp.h

**文件功能** 声明软件多核后端的状态和对外控制接口。

**主要函数/类型**
- `AtomicSMPCores` 同时实现 `CPUGroupInterface` 和 `SimObject`，持有主存、各核状态、LR/SC 保留记录和时钟计数。
- `CoreState` 保存单核 PC、寄存器、页表根、ASID、TLB、异常信息和 futex 屏蔽地址。
- `get_current_tick()` 和 `get_current_utick(...)` 分别读取全局周期数和指定核心的运行周期数。

## src/cpuv2/cpuinterface2.cpp

**文件功能** 实现 HTP 请求入队和返回值提取，统一不同后端使用的字段布局和返回顺序。

**主要函数**
- `htp_push_set_mmu(...)`、`htp_push_redirect(...)`、`htp_push_next(...)` 等构造核控制请求。
- `htp_push_regacc_write(...)`、`htp_push_pxymem_write(...)`、`htp_push_pxymem_page_write(...)` 分别封装寄存器、物理地址和整页写入。
- `htp_pop_next(...)` 提取核编号、PC、异常原因和参数，`htp_pop_regacc_read(...)`、`htp_pop_pxymem_read(...)`、`htp_pop_page_read(...)` 取出对应读结果。

## src/cpuv2/cpuinterface2.h

**文件功能** 声明系统层访问软件处理器、串口和套接字后端的统一接口。

**主要函数/类型**
- `CPUGroupInterface` 定义核控制、MMU 配置、TLB 刷新、寄存器和物理内存访问、计时及 futex 屏蔽操作。
- `next(...)` 等待下一个处理器事件，`process_frames(...)` 批量处理帧队列。
- `HTPFrames` 是由 `HTPFrame` 组成的双端队列，配套的 `htp_push_*` 和 `htp_pop_*` 函数负责追加请求和取回结果。

## src/easylogging++.cpp

**文件功能** 实现随项目提供的 Easylogging++ 日志库，负责配置解析、日志格式化和输出分派。

**主要函数**
- `Logger::configure(...)` 和 `Logger::reconfigure()` 应用日志级别、格式和输出位置等配置。
- `LogDispatcher::dispatch()` 将日志交给已注册的回调，`DefaultLogDispatchCallback::dispatch(...)` 处理默认输出。
- `Loggers::reconfigureAllLoggers(...)` 批量更新已注册的日志器。

## src/easylogging++.h

**文件功能** 定义 Easylogging++ 的宏、日志对象和扩展接口。

**主要函数/类型**
- `Configurations` 保存日志配置，`Logger` 管理单个日志器，`Loggers` 提供全局访问入口。
- `LogMessage` 描述一条日志，`Writer` 收集通过 `LOG(...)` 等宏写入的消息。
- `INITIALIZE_EASYLOGGINGPP` 在程序入口所在的编译单元中初始化日志库。

## src/elfio/elf_types.hpp

**文件功能** 定义 ELFIO 使用的 ELF 常量、定长整数类型和文件内数据布局。

**主要类型**
- `Elf32_Ehdr`、`Elf64_Ehdr` 描述文件头，`Elf32_Phdr`、`Elf64_Phdr` 描述程序头，`Elf32_Shdr`、`Elf64_Shdr` 描述节头。
- `Elf64_Sym`、`Elf64_Rel`、`Elf64_Rela`、`Elf64_Dyn` 分别描述 64 位符号、两类重定位项和动态链接项，另有对应的 32 位结构。

## src/elfio/elfio.hpp

**文件功能** 提供 ELFIO 的文件级读写入口，`ThreadV2` 通过该接口读取目标程序和动态库。

**主要函数/类型**
- `ELFIO::elfio` 持有 ELF 文件头，通过 `sections` 和 `segments` 集合访问节和程序段。
- `load(...)` 从文件或输入流读取 ELF，调用 `load_sections(...)` 和 `load_segments(...)` 建立节与程序段的关联。
- `create(...)` 初始化新文件，`save(...)` 安排文件布局并写出各部分数据。
- `validate()` 检查 ELF 布局并返回诊断文本。

## src/elfio/elfio_array.hpp

**文件功能** 读写 ELF 中按固定元素宽度排列的数组节。

**主要函数/类型**
- `array_section_accessor_template` 按元素类型解释节数据，通过 `get_entries_num()`、`get_entry(...)` 和 `add_entry(...)` 查询数量、读取和追加元素。

## src/elfio/elfio_dump.hpp

**文件功能** 将 ELF 元数据及节、段内容格式化为可读文本。

**主要函数/类型**
- `dump::header(...)`、`section_headers(...)`、`segment_headers(...)` 输出文件头、节头表和程序头表。
- `symbol_tables(...)`、`notes(...)`、`dynamic_tags(...)` 分别输出符号表、注记和动态链接信息。
- `section_datas(...)`、`segment_datas(...)` 输出节和程序段中的原始数据。

## src/elfio/elfio_dynamic.hpp

**文件功能** 访问 ELF 动态链接节，处理标签、数值和关联字符串表之间的关系。

**主要函数/类型**
- `dynamic_section_accessor_template` 根据 ELF 位宽选择动态项布局。
- `get_entry(...)` 读取指定动态项并解析字符串类标签，`add_entry(...)` 追加数值或字符串形式的动态项。

## src/elfio/elfio_header.hpp

**文件功能** 封装 ELF 文件头的字段访问和序列化。

**主要函数/类型**
- `elf_header` 定义文件类型、机器架构、入口地址和各表偏移等字段的访问接口。
- `elf_header_impl` 按 32 位或 64 位文件头布局实现 `load(...)`、`save(...)` 和字段的字节序转换。

## src/elfio/elfio_modinfo.hpp

**文件功能** 解析和构造 ELF 的 `.modinfo` 模块属性节。

**主要函数/类型**
- `modinfo_section_accessor_template` 通过 `process_section()` 解析属性记录，提供 `get_attribute(...)` 和 `add_attribute(...)` 读取或追加键值对。

## src/elfio/elfio_note.hpp

**文件功能** 处理 ELF 节或程序段中带名称、类型和描述数据的注记。

**主要函数/类型**
- `note_section_accessor` 和 `note_segment_accessor` 分别以节和程序段为数据源。
- `get_notes_num()`、`get_note(...)` 查询注记数量和内容，`add_note(...)` 按对齐要求追加记录。

## src/elfio/elfio_relocation.hpp

**文件功能** 读写 ELF 的 REL 和 RELA 重定位节。

**主要函数/类型**
- `relocation_section_accessor_template` 根据 ELF 位宽和重定位类型处理偏移、符号索引、重定位类型及附加值。
- `get_entry(...)`、`set_entry(...)`、`add_entry(...)` 读取、修改或追加重定位项。
- `swap_symbols(...)` 在符号顺序变化时交换重定位项引用的符号索引。

## src/elfio/elfio_section.hpp

**文件功能** 定义 ELF 节头字段、节数据缓冲和文件读写逻辑。

**主要函数/类型**
- `section` 提供节名、类型、标志、地址、偏移、大小和对齐等属性的访问接口。
- `section_impl` 实现节头和数据的装载与保存，支持延迟读取及压缩节处理。
- `get_data()`、`set_data(...)`、`append_data(...)`、`insert_data(...)` 访问或修改节内容。

## src/elfio/elfio_segment.hpp

**文件功能** 封装 ELF 程序头、程序段数据及段与节的关联关系。

**主要函数/类型**
- `segment` 提供段类型、虚拟地址、文件大小、内存大小和权限等装载信息。
- `segment_impl` 实现程序头和段数据的读写，`add_section(...)`、`add_section_index(...)` 记录所属节，`get_section_index_at(...)` 查询节索引。

## src/elfio/elfio_strings.hpp

**文件功能** 按字节偏移访问 ELF 字符串表。

**主要函数/类型**
- `string_section_accessor_template` 通过 `get_string(...)` 读取指定偏移的字符串，`add_string(...)` 追加字符串并返回起始偏移。

## src/elfio/elfio_symbols.hpp

**文件功能** 读取、查找和构造 ELF 符号表。

**主要函数/类型**
- `symbol_section_accessor_template` 关联符号表与字符串表，`get_symbol(...)` 可按索引、名称或地址查询符号。
- `hash_lookup(...)` 和 `gnu_hash_lookup(...)` 分别利用传统 ELF 哈希表和 GNU 哈希表查找符号。
- `add_symbol(...)` 添加符号，`arrange_local_symbols(...)` 将局部符号移到符号表前部。

## src/elfio/elfio_utils.hpp

**文件功能** 提供 ELFIO 各类读写器共用的字节序、地址换算和压缩接口。

**主要函数/类型**
- `endianess_convertor` 根据宿主与文件的字节序转换多字节字段。
- `address_translation` 描述地址区间映射，`address_translator` 按这些映射换算读取位置。
- `compression_interface` 定义节数据压缩和解压的抽象接口。

## src/elfio/elfio_version.hpp

**文件功能** 通过 `ELFIO_VERSION` 定义项目内置的 ELFIO 版本号。

## src/elfio/elfio_versym.hpp

**文件功能** 访问 GNU 符号版本索引和动态库版本依赖信息。

**主要函数/类型**
- `versym_section_accessor_template` 通过 `get_entry(...)`、`modify_entry(...)` 和 `add_entry(...)` 读取、修改或追加版本索引。
- `versym_r_section_accessor_template` 解析版本需求记录，读取依赖的文件名和版本名。

## src/htp.hpp

**文件功能** 定义系统层和处理器后端共用的 HTP 操作码、帧结构及各字段的传输长度。

**主要函数/类型**
- `HTOP` 将 `SEROP_*` 编号映射到核控制、寄存器、内存、时钟和 futex 操作。`CPUID_ALLHALT` 表示所有核心均已停机。
- `HTPFrame` 保存操作码、核编号、三个标量字段 `x1` 至 `x3` 和字节数组 `d1`。
- `HTOPMeta` 和 `HTOP_DEFAULT_METAS` 分别定义并列出每种请求与响应是否包含核编号、各字段占用的字节数。

## src/huge_number.h

**文件功能** 提供可变精度的有符号整数运算。

**主要函数/类型**
- `dozerg::HugeNumber` 分开保存符号和多字整数数据，重载算术、比较及流输出运算符。
- `toString(...)` 将数值转换为二、八、十或十六进制字符串，可选择大写数字和进制前缀。

## src/launch/launchv2.hpp

**文件功能** 解析目标程序的运行参数，按运行模式创建处理器后端和 `SMPSystemV2`，启动仿真并输出统计。

**主要函数**
- `parse_workload(...)` 填充 `SimWorkload`，读取栈大小并根据 `workload.ld_path` 构造 `LD_LIBRARY_PATH` 和动态库搜索路径。
- `mpv2(...)` 读取核数、内存基址和容量，创建 `AtomicSMPCores` 并注册为仿真对象。
- `mpser(...)` 根据设备路径和波特率创建 `SerialFPGAAdapter`，`mpudsocket(...)` 根据套接字路径创建 `UDSocketAdapter`，两者均注册为跟踪对象。

## src/launch/test_pgtable.hpp

**文件功能** 构造页表操作场景，展示映射建立、页表复制及写时复制前后的变化。

**主要函数**
- `test_pgtable()` 对堆、共享映射、私有映射和文件映射执行页表操作，打印父子页表及目标内存更新。
- `apply(...)` 按物理页归集写入记录，`printpgs(...)` 和 `printcps(...)` 分别打印各页写入和页复制记录。

## src/launch/test_serial.hpp

**文件功能** 提供目标设备的寄存器、内存、地址转换和多核执行测试。

**主要函数**
- `create_test_device(...)` 根据 `test.target` 创建串口或 Unix 域套接字适配器。部分需要直接操作 FPGA 的用例单独创建串口适配器。
- `test_serial_1(...)` 至 `test_serial_3(...)` 检查寄存器、单地址访存、整页读写和页复制。
- `test_serial_4(...)` 至 `test_serial_7(...)` 分别测试 MMU 与重定向、随机 DDR 读写、更新页表后恢复执行以及整数和浮点寄存器读写。
- `test_serial_mem(...)`、`test_serial_4c1(...)`、`test_serial_futex(...)` 分别提供内存校验、四核执行和 futex 测试。

## src/main.cpp

**文件功能** 实现命令行入口，加载配置并分派运行模式和测试命令。

**主要函数**
- `main(...)` 初始化运行环境，解析配置、字符串、数值、环境变量及 `-w` 后的目标程序参数。
- `execution()` 将 `sim`、`serial`、`uds` 分派到 `mpv2(...)`、`mpser(...)`、`mpudsocket(...)`，并按测试命令调用设备、页表、解码器和配置等测试入口。

## src/serial/serialfpga.cpp

**文件功能** 实现串口 FPGA 后端，将处理器操作转换为字节流并解析目标端响应。

**主要函数**
- `SerialFPGAAdapter::SerialFPGAAdapter(...)` 打开并配置串口，`_read_serial(...)`、`_write_serial(...)` 负责底层数据传输。
- `_perform_op(...)` 处理单条命令的请求和应答，供核控制、寄存器访问和物理内存操作调用。
- `process_frames(...)` 按收发缓冲容量对请求分批，交给 `_perform_frames(...)` 处理，整页读写由 `_perform_pgrdwt_frame(...)` 单独传输。
- `_send_frame(...)` 和 `_recv_frame(...)` 按操作码打包请求字段并从响应中还原返回值。

## src/serial/serialfpga.h

**文件功能** 声明串口 FPGA 适配器、收发缓冲类型和协议编解码接口。

**主要函数/类型**
- `SerialFPGAAdapter` 实现 `CPUGroupInterface` 和 `TraceObject`，提供处理器控制、访存、计时及调试接口。
- `BufT` 保存待传输的字节，`_append_int(...)`、`_append_buf(...)` 和 `_pop_int(...)` 负责整数与数据块的装入和取出。

## src/simerror.cpp

**文件功能** 将仿真状态码转换成可读名称。

**主要函数**
- `init_simerror_name_table()` 建立枚举值与名称的映射。
- `error_name(...)` 首次查询时初始化映射表，未识别的状态码以 `unknown#` 加数值表示。

## src/simerror.h

**文件功能** 定义指令执行和访存接口使用的状态码及错误附加信息。

**主要函数/类型**
- `SimError` 枚举成功、非法指令、地址或权限错误、忙、未命中及需要重执行等状态。
- `SimErrorData` 将状态码与三个附加参数组合，`error_name(...)` 提供状态名称查询。

## src/simroot.cpp

**文件功能** 管理已注册的仿真对象和跟踪对象，汇总统计并在异常时转储状态。

**主要函数**
- `add_sim_object(...)`、`add_trace_object(...)` 按名称登记对象，`debug_trace_object(...)` 统一切换跟踪对象的调试开关。
- `print_statistic()` 先调用 `dump_core()`，再将各对象的统计写入输出目录下的 `statistic.txt`。`clear_statistic()` 清空各对象的统计。
- `dump_core()` 将各对象的状态写到 `root.core_path` 指定的文件，并关闭已登记的日志文件。
- `create_log_file(...)`、`log_line(...)`、`destroy_log_file(...)` 管理按行输出或仅保留最近若干行的日志。

## src/simroot.h

**文件功能** 声明仿真对象管理、统计、日志和故障诊断接口。

**主要函数/类型**
- `simroot_assert(...)` 和 `simroot_assertf(...)` 在断言失败时调用 `simroot::dump_core()`，报告出错位置并终止程序。
- `LogFileT` 是日志句柄，`create_log_file(...)` 的行数参数控制保留最近若干行、禁用记录或直接写入。
- `test::test_simroot()` 提供仿真框架测试入口。

## src/spinlocks.cpp

**文件功能** 使用原子计数和比较交换实现读写自旋锁。

**主要函数**
- `SpinRWLock::read_lock()`、`read_unlock()` 在没有写者独占时增加读者计数，读操作结束后减少计数。
- `write_lock()`、`write_unlock()` 在锁空闲时取得独占访问权，写操作结束后恢复空闲状态。

## src/spinlocks.h

**文件功能** 提供宿主线程使用的互斥锁、读写锁和同步屏障。

**主要类型**
- `DefaultLock` 和 `DefaultBarrier` 分别封装 pthread 互斥锁和屏障。
- `SpinLock` 使用原子标志实现互斥，`SpinRWLock` 用原子整数记录共享读或独占写状态。
- `SpinBarrier` 通过到达线程数和轮次计数实现可重复使用的自旋屏障。

## src/statistic.h

**文件功能** 定义 `CPUStat`，记录处理器运行周期数、停机周期数和完成的指令数。

## src/sysv2/hostfile.cpp

**文件功能** 仅包含 `hostfile.h`，当前没有独立的函数实现。文件描述符表操作见 `threadv2.h`，文件系统调用见 `sysv2.cpp`。

## src/sysv2/hostfile.h

**文件功能** 定义目标文件描述符对应的宿主文件状态。

**主要类型**
- `FileDescriptor` 保存宿主文件描述符、引用计数、文件大小、访问位置和路径，`file_buffers` 记录文件页与目标物理页的对应关系。

## src/sysv2/ioctls.cpp

**文件功能** 查询系统调用代理支持的终端控制命令及其参数布局。

**主要函数**
- `get_ioctl_cmd_info(...)` 将 `TCGETS` 标记为读，将 `TCSETS`、`TCSETSF`、`TCSETSW` 标记为写，参数长度均为 36 字节。未知命令返回零标志和零长度。

## src/sysv2/ioctls.h

**文件功能** 定义 `ioctl` 命令的属性标志和查询接口。

**主要函数/类型**
- `IoctlT` 承载 `IOC_V`、`IOC_R`、`IOC_W` 和 `IOC_NOARG` 等标志，`get_ioctl_cmd_info(...)` 返回命令属性与参数字节数。

## src/sysv2/pagememv2.cpp

**文件功能** 在宿主侧维护目标机的多级页表，记录需要同步到目标物理内存的写入，并管理物理页引用计数。

**主要函数**
- `PageTable4K::PageTable4K(...)` 创建 Sv39 或 Sv48 页表。从父页表构造子页表时，仅为已分配的物理页增加引用，保留共享区间的写权限，将其余可写页在父子页表中都标记为写时复制。
- `pt_get(...)` 按虚拟页号逐级查找叶子页表项，可同时返回该表项在目标物理内存中的地址。
- `pt_insert(...)`、`pt_update(...)`、`pt_erase(...)` 增删改页表项，并将对应的目标内存更新追加到写入列表。
- `PhysPageAllocatorV2::alloc()` 分配物理页，`reuse(...)` 增加引用，`free(...)` 在最后一个引用释放后回收页面。

## src/sysv2/pagememv2.h

**文件功能** 定义物理页分配器、4 KiB 页表和待提交的目标内存操作。

**主要函数/类型**
- `TgtMemSet64` 描述从物理地址开始的连续 64 位写入，`TgtMemSetList` 保存写入序列，`TgtPgCpy` 记录整页复制的源和目的页号。
- `PAGE0` 至 `PAGE3` 表示各级页表节点，`PTType` 选择 Sv39 或 Sv48，`PageTable4K` 封装页表的查询和修改。
- `PTE_COW` 标记写时复制，`PTE_NALLOC` 标记尚未分配物理页的映射。
- `PhysPageAllocatorV2` 维护空闲页列表和已分配页的引用计数，提供共享状态与剩余容量查询。

## src/sysv2/pagetablev2.cpp

**文件功能** 实现线程地址空间管理，将 ELF 装载、堆增长、文件映射和缺页处理转换为页表及物理页操作。

**主要函数**
- `init_elf_seg(...)` 按程序段权限和文件内容初始化页面，`alloc_brk(...)` 为增长的堆分配并清零新页。
- `alloc_mmap(...)` 和 `alloc_mmap_fixed(...)` 分别在自动选择或指定的地址建立映射，`free_mmap(...)` 释放映射，`alloc_mremap(...)` 调整映射范围。
- `apply_cow_nonalloc(...)` 检查缺页地址是否落在已有映射中，必要时补建页表项，再调用 `apply_cow(...)`。
- `apply_cow(...)` 根据映射类型分配零页、装入文件数据、复用共享页或复制私有页，并记录需要刷新的虚拟页号。
- `mprotect(...)` 更新页面访问权限，`msync_get_ppns(...)`、`msync_writeback(...)` 收集并回写共享文件映射的数据。

## src/sysv2/pagetablev2.h

**文件功能** 声明线程地址空间的布局及映射管理接口。

**主要函数/类型**
- `ThreadPageTableV2` 组合 `PageTable4K` 和 `VirtMemSegTable`，分别管理页表项和虚拟地址区间，支持从父地址空间构造新页表。
- `pt_get(...)` 和 `get_page_table_base()` 提供页表项和页表根地址查询。
- `init_brk(...)` 设置初始堆边界，`get_dyn_load_addr()` 返回动态装载地址，`init_elf_seg(...)` 声明程序段装载接口。

## src/sysv2/sysv2.cpp

**文件功能** 实现多核系统的启动和事件循环，在宿主侧处理 RV64 用户程序的系统调用、缺页异常和线程调度。

**主要函数**
- `SMPSystemV2::SMPSystemV2(...)` 创建物理页分配器和初始线程，设置入口 PC 与栈指针，调用 `init_target_memory(...)` 初始化目标内存。
- `run_sim()` 根据处理器上报的事件分派系统调用或缺页处理，提交重定向或停机请求，再取下一个事件，直到所有核心停机。
- `SYSCALL_CASE_V2` 和 `SYSCALL_DEFINE_V2` 将调用号与处理函数关联。文件读写、`futex`、`clone`、`mmap`、`wait4` 等实现可按调用名查找。
- `_push_context_stack(...)`、`_pop_context_and_execute(...)` 保存和恢复寄存器上下文，`switch_next_thread_and_execute(...)` 处理线程退出、主动让出和等待时的切换。
- `insert_ready_thread_and_execute(...)` 重新调度就绪线程，`poll_wait_thread_function(...)`、`blkread_wait_thread_function(...)` 等处理宿主侧阻塞等待。
- `_memcpy_to_target(...)`、`_memcpy_from_target(...)` 在宿主和目标地址空间之间复制数据，`target_memops_to_htp_frame(...)` 将写入和整页复制列表转换成 HTP 帧。
- `wake_up_wait_threads(...)` 将正常退出码编码为 `wait4` 状态，唤醒等待者或暂存退出记录，供 `try_wait(...)` 查询。
- `_page_fault_rx(...)` 处理取指和读缺页，`_page_fault_w(...)` 处理写缺页。修复映射后请求刷新 TLB，并返回原 PC 以重试指令。

## src/sysv2/sysv2.h

**文件功能** 声明多核系统状态、调度队列、阻塞等待记录和系统调用处理接口。

**主要函数/类型**
- `SMPSystemV2` 关联处理器组与物理页分配器，维护线程表、线程组和 `running_threads`、`ready_threads`、`waiting_threads`。
- `SWFLAG_EXIT`、`SWFLAG_YIELD`、`SWFLAG_WAIT` 区分线程换出的原因。
- `FutexWaitThread` 保存等待线程、掩码和原核编号，`futex_wait_thread_insert(...)`、`futex_wait_thread_pop(...)` 按物理地址管理等待队列。
- `PollWaitThread`、`SelectWaitThread`、`SleepWaitThread` 和 `BlockreadWaitThread` 保存异步等待期间所需的宿主参数和目标线程信息。
- `SYSCALL_FUNC_NAME_V2` 和 `SYSCALL_CLAIM_V2` 根据调用号与名称生成各系统调用的成员函数声明。

## src/sysv2/threadv2.cpp

**文件功能** 实现初始线程创建、子线程资源继承、ELF 装载和用户栈初始化。

**主要函数**
- `ThreadV2::ThreadV2(...)` 从工作负载创建初始线程，或从父线程创建子线程。创建子线程时按 `CLONE_VM`、`CLONE_FILES`、`CLONE_SIGHAND` 决定是否共享地址空间、文件表和信号处理状态。
- `elf_exec(...)` 用 ELFIO 读取主程序的 `PT_LOAD` 段，按需查找并装载解释器，在栈上布置参数、环境变量和辅助向量，返回启动入口和栈指针。
- `elf_load_dyn_lib(...)` 在动态装载区映射 ELF 程序段，计算装载基址和修正后的入口地址。
- `_elf_pf_to_pgflg(...)` 将 ELF 程序段的读、写、执行权限转换为内部页面标志。

## src/sysv2/threadv2.h

**文件功能** 定义目标线程的执行状态、资源引用和文件描述符表操作。

**主要函数/类型**
- `ThreadV2` 保存线程及线程组编号、父子关系、地址空间、文件表、信号状态、资源限制和寄存器上下文栈。
- `ThreadState` 区分就绪、执行和等待状态，`CloneParams` 描述创建子线程所需的标志、栈、TLS 和线程编号写回地址。
- `fdtable_trans(...)`、`fdtable_insert(...)`、`fdtable_pop(...)` 按目标文件描述符查找、登记和移除 `FileDescriptor`。
- `TgtVMemSet` 记录线程恢复时需要写入目标虚拟地址的数据。

## src/sysv2/vsegtablev2.cpp

**文件功能** 按虚拟页号维护有序的映射区间，并在复制地址空间时收集共享区间。

**主要函数**
- `VirtMemSegTable::VirtMemSegTable(...)` 初始化地址范围，或复制父表、收集共享区间并增加关联文件的引用计数。
- `find_pos(...)` 检查当前 `brk` 之后的空间能否容纳指定页数，`insert(...)` 检查边界与重叠并按起始页号插入。
- `erase(...)` 删除指定页区间，必要时拆分原映射，并返回被移除的片段。
- `get(...)` 查找包含某一虚拟页的映射，`getrange(...)` 收集与给定范围相交的映射。

## src/sysv2/vsegtablev2.h

**文件功能** 定义虚拟内存段的描述信息和区间管理接口。

**主要类型**
- `VMSegInfo` 记录起始虚拟页号、页数、映射属性、说明、文件描述符和文件偏移。
- `VirtMemSegTable` 保存可用地址边界、段列表和分配位置，提供区间插入、删除和查询接口。

## src/tickqueue.cpp

**文件功能** 实现跨周期队列的随机操作测试。

**主要函数**
- `test::test_simpletickqueue()` 随机交替执行推进周期、入队和出队，用递增序号检查 FIFO 顺序。
- `test::test_tickqueue()` 当前调用 `test_simpletickqueue()` 并返回测试结果。

## src/tickqueue.h

**文件功能** 提供暂存当前周期写入并在 `apply_next_tick()` 时更新可见数据的容器模板。

**主要函数/类型**
- `TickList` 和 `LimitedTickList` 提供延迟插入的链表，后者限制输入宽度和容量。
- `TickMap`、`TickMultiMap` 和 `TickSet` 分别对单值映射、多值映射和集合暂存插入操作。
- `SimpleTickQueue` 将输入缓冲、内部队列和输出缓冲分开，按配置的输入输出宽度和队列容量在周期边界传递数据。

## src/udsocket/udsocket.cpp

**文件功能** 实现 Unix 域流式套接字客户端，通过本地连接批量收发 HTP 帧。

**主要函数**
- `UDSocketAdapter::UDSocketAdapter(...)` 创建 `AF_UNIX` 套接字并连接指定路径。
- `process_frames(...)` 根据 `HTOP_DEFAULT_METAS` 计算请求和响应长度，按顺序编码请求，检查响应操作码并将结果填回原帧。
- `send_blocked(...)` 和 `recv_blocked(...)` 循环收发，直到完成指定字节数的传输。

## src/udsocket/udsocket.h

**文件功能** 声明套接字后端，并将处理器组的单次操作封装为 HTP 帧。

**主要函数/类型**
- `UDSocketAdapter` 实现 `CPUGroupInterface` 和 `TraceObject`，提供核控制、MMU、访存、时钟和 futex 接口。
- `_process_single_op(...)` 将单帧放入队列，复用 `process_frames(...)` 完成通信并取回结果。
- `next(...)` 从响应中提取核编号、PC、异常原因和参数，通过 `CPUID_ALLHALT` 判断是否还有核心在运行。
