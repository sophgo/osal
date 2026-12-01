# OSAL 三后端压力测试报告

日期：2026-11-11

## 1. 测试目标

本报告覆盖 Linux kernel 5.10、AliOS/Rhino、RT-Thread 三个 OSAL 后端的高频并发场景，重点验证：

- Linux-first 语义在超时、trylock、timer stop、错误码返回上的一致性。
- 多线程 atomic/mutex 竞争下计数不丢失。
- completion 的单次完成、`complete_all` 持久性和 infinite-wait 成功返回。
- timer、delayed work、workqueue 在高频创建、调度、取消、销毁时的稳定性。
- delayed work 执行期重排队与同步取消之间的生命周期安全。
- 线程创建、有限负载执行、停止和销毁的跨后端 join 语义。

测试不把后端调度的绝对耗时当作通过条件；绝对耗时依赖 CPU、tick rate、workqueue 优先级和板级配置。通过条件是语义正确、最终计数正确、无死锁、无 use-after-free、无资源泄漏症状。

## 2. 语义基准

| 契约 | 断言 |
|---|---|
| 一个 OSAL jiffy | 等于一个 native backend tick |
| finite timeout 超时 | semaphore 返回 `OSAL_ETIMEDOUT`；completion 返回 `0` |
| finite timeout 成功 | completion 返回正剩余 jiffies，最小为 `1` |
| infinite completion 成功 | 返回 `OSAL_TIMEOUT_INFINITE` |
| `osal_sem_trydown()` | `0` acquired，`1` not acquired |
| `osal_mutex_trylock()` | `1` acquired，`0` not acquired |
| `osal_timer_stop()` | active timer 返回 `1`，inactive timer 返回 `0` |
| native RTOS positive error | 不穿透公共 API |
| unsupported / overflow | 分别返回 `OSAL_ENOSYS` / `OSAL_EOVERFLOW` |

完整 API 兼容矩阵见 `docs/OSAL_COMPATIBILITY.md`。

## 3. 用例矩阵

| 场景 | 覆盖 API | 默认压力 | 通过条件 |
|---|---|---|---|
| atomic/mutex contention | `osal_kthread_*`、`osal_atomic_*`、`osal_mutex_*`、`osal_completion_*` | 4 workers x 1000 loops | atomic 总数、mutex 保护总数为精确值；每个 `osal_kthread_destroy(task, 1)` 正常返回且测试不挂死 |
| timeout semantics loop | `osal_sem_down_timeout()`、`osal_wait_for_completion_timeout()`、`osal_complete_all()`、reinit | 100 loops，每轮 1-2 jiffies | 空对象必须超时；预完成对象必须成功；`complete_all` 可重复等待 |
| timer churn | init/start/mod/stop/destroy_sync + callback private data | 200 churn + 1 execution sample | API 成功，destroy sync 后无悬挂回调，至少一次 callback |
| delayed work churn | schedule/cancel_sync/destroy | 200 loops，每 16 次一个 0-delay 样本，其余 1-3 ms delay | 无失败调度/取消，至少一次 callback，destroy 后 work 可复用/释放 |
| execution-time reschedule | handler 内 `schedule(work, 0)` + 主线程 cancel | 50 x 3 executions | 每轮必须产生初始执行加两次执行期重排队 |
| workqueue churn | normal/high-priority schedule、flush、destroy | 200 loops | 每次 flush 前后 callback 计数增加，无失败 |

默认宏定义在 `test/osal_stress_test.c`，可在编译命令中覆盖：

```c
OSAL_STRESS_WORKERS
OSAL_STRESS_WORKER_LOOPS
OSAL_STRESS_TIMEOUT_LOOPS
OSAL_STRESS_CHURN_LOOPS
OSAL_STRESS_RESCHEDULE_LOOPS
OSAL_STRESS_STACK_SIZE
```

板端首次冒烟可把 `OSAL_STRESS_WORKER_LOOPS` 降为 `100`，`OSAL_STRESS_CHURN_LOOPS` 降为 `50`。长时间压力建议把 worker loop 提升到 `5000` 以上，并连续运行至少 100 轮。

## 4. 执行入口

### AliOS / RT-Thread

命令行执行：

```text
osal_stress_test
```

或执行全部测试：

```text
osal_test_all
```

### Linux kernel

加载测试模块后：

```sh
echo stress > /proc/osal_test
dmesg | tail -n 80
```

执行全部测试：

```sh
echo test_all > /proc/osal_test
```

判定输出：

```text
[success] OSAL stress passed: scenarios=6 elapsed_ms=...
```

任何 `[failed] OSAL stress failed` 及其后面的失败项都视为不通过。

## 5. 本机验证结果

| 项目 | Linux kernel 5.10.4 | AliOS/Rhino | RT-Thread |
|---|---|---|---|
| 压力测试源码编译 | Pass，随 `CONFIG_BUILD_TEST=1` 完整编译并链接进 `osal_osal_test.ko` | Pass，全部 24 个 `test/*.c` 交叉语法检查通过 | Pass，`osal_stress_test.c` 和 `osal_test_all.c` 交叉语法检查通过 |
| Linux 后端完整模块构建 | Pass，`osal_osal.ko`、`osal_osal_test.ko` 均生成；vermagic 为 `5.10.4 ... riscv` | 不适用 | 不适用 |
| 后端源码批量语法检查 | 由完整模块构建覆盖 | 全部 24 个测试源覆盖；仓库未提供独立测试固件目标 | 30 个源码检查，2 个已知外部头文件失败：`osal_addr.c` memory-pool 声明、`osal_fileops.c` `dfs_file.h` |
| 真实 runtime 压力 | Not run on target | Not run on target | Not run on target |

5.10 编译基准：

- Kernel source：Linux 5.10.4，commit `219d2fec3d2d`。
- Board output：`cv1900b_wevb_0019a_spinor`，`ARCH=riscv`，RISC-V 64 位，preempt，modules enabled。
- Toolchain：`riscv64-unknown-linux-musl-gcc` 10.2.0。
- 命令等价于：`make -f Makefile.linux CONFIG_BUILD_TEST=1 CHIP_ARCH_L=osal KERNEL_DIR=<5.10-output> ARCH=riscv CROSS_COMPILE=riscv64-unknown-linux-musl- -j8`。
- 当前 `/media/cvitek/jinhui/single_alios/linux_5.10` 只有该板型的 `.config` 片段，不是完整 prepared kernel tree；本次使用同板型的完整 prepared 5.10.4 tree 完成验证。

说明：本机没有可加载该 RISC-V 模块的 CV190x Linux 目标，也没有可运行该 OSAL 测试的 AliOS/RT-Thread QEMU 或板端环境。因此本报告不虚构 runtime 通过率、耗时或迭代轮数。

## 6. 板端记录表

每次目标板执行后补充：

| 后端 | 目标/镜像 | tick rate | 参数 | 轮次 | 结果 | elapsed_ms | 现象/堆栈/泄漏检查 |
|---|---|---:|---|---:|---|---:|---|
| Linux kernel |  |  | default | 0 | Not run |  |  |
| AliOS/Rhino |  |  | default | 0 | Not run |  |  |
| RT-Thread |  |  | default | 0 | Not run |  |  |

建议板端除日志外同时采集：

- 连续执行轮数和失败项。
- 最高任务栈水位或栈溢告警。
- workqueue/timer 线程 CPU 占比。
- 堆使用量在 destroy 后是否回落。
- kernel panic、hard fault、scheduler assert、use-after-free 或 double-free 日志。

## 7. 结论与风险

压力测试已按 Linux-first 契约实现，并覆盖跨后端最容易出语义偏差的等待返回值、线程 join、异步对象生命周期和执行期重排队路径。当前本机只能完成编译级验证；三系统真实压力结论必须以 CV190x 目标板连续运行结果为准。

已知环境限制：

- Linux 5.10 tree 必须包含厂商 `drivers/staging/android/ion` 头文件；OSAL Makefile 已显式加入该 include 路径。
- 当前 `single_alios/linux_5.10` checkout 未包含 kernel source，板端复验时应换成同分支、同板型的完整 prepared 5.10 output。
- RT-Thread 本地 sparse 头环境对 `osal_addr.c`、`osal_fileops.c` 有已知不完整声明问题，不能代表目标工程构建结果。
- 不同 RTOS tick rate 会改变测试耗时，但不得改变上述返回值和计数语义。
