# Interop 与内存

头文件：[`services/interop.h`](../../include/cabbird/sdk/services/interop.h)、
[`services/il2cpp.h`](../../include/cabbird/sdk/services/il2cpp.h)、
[`services/core.h`](../../include/cabbird/sdk/services/core.h)

这一族服务会**改变进程状态**，因此是 capability 策略的重点。

| 服务 | capability |
|---|---|
| `cabbird.interop.hook` | `interop-hook` |
| `cabbird.interop.patch` | `interop-patch` |
| `cabbird.interop.signature` | `interop-signature` |
| `cabbird.unity.il2cpp` | `unity-il2cpp` |
| `cabbird.core` 的 `read_memory` / `write_memory` / `patch_memory` | `memory-read` / `memory-write` |

## 1. `cabbird.interop.hook`（v1 / v2）

```c
typedef enum CabbirdHookKindV1 {
    CABBIRD_HOOK_V1_FUNCTION = 1,
    CABBIRD_HOOK_V1_IAT      = 2,
    CABBIRD_HOOK_V1_EXPORT   = 3,
    CABBIRD_HOOK_V1_VTABLE   = 4
} CabbirdHookKindV1;

typedef struct CabbirdHookRequestV1 {
    uint32_t struct_size;
    uint32_t kind;
    uintptr_t target;
    void* detour;
    CabbirdStringViewV1 label;
} CabbirdHookRequestV1;
```

| 入口 | 说明 |
|---|---|
| `create(user, request, *original, *handle)` | 安装 hook；`*original` 回传可调用的原函数指针，`*handle` 是 scope 拥有的句柄 |
| `release(user, handle)` | 卸载 |
| `begin_callback(user, hook, *callback_lease)` | **进入你的 detour 之前必须调用**，拿一张回调租约 |
| `end_callback(user, lease)` | 离开 detour 时归还 |

> [!IMPORTANT]
> `begin_callback` / `end_callback` 不是可选的礼节。没有租约时，宿主在卸载流程里
> **排空在飞回调**这一步无法知道你的代码还在栈上，于是它会在你还在执行时报告「已排空」
> 并卸载 DLL。`plugins/DamageReplay` 的 detour 就是按这个模式写的。

### V2 生命周期与共享调用链

以相同服务 ID 查询最低版本 2，得到 `CabbirdHookServiceV2`，capability 仍为 `interop-hook`。
表的 V1 前缀与所有旧结构布局保持不变；最低版本 1 仍返回 V1 表。
V1 `create` 先写回 `original` 和 handle 再启用，V2 `create_v2` 默认禁用。

| V2 入口 | 合同 |
|---|---|
| `create_v2(user, spec, info)` | 校验 `struct_size`，返回 Scope 所有的 handle、规范目标与固定地址的 `original` 存根 |
| `enable` / `disable` | 幂等切换逻辑节点，只更新宿主 RW 数据指针，不重新打补丁或挂起线程 |
| `state` | 返回启用状态、优先级、链位置、逻辑节点总数和近似在飞回调数；禁用节点位置为 `UINT32_MAX` |
| `read_original_bytes` | 读取内存并叠加宿主保存的原始序言，供已被 Hook 目标的入口验证使用 |
| `release` | 摘链并在锁外排空回调，仅最后一个节点离开时撤销物理补丁；detour 内自释放返回 `CONFLICT` |

同一规范代码地址只安装一个物理锚点，多个插件按 `priority` 降序、同优先级注册顺序组成调用链。
插件优先级钳制到 `[-1000, 1000]`，宿主关键 Hook 使用范围外的保留优先级。
`original` 调用当前节点之后的节点，最后才到原函数；它不是绕过其他插件的原始 trampoline。
节点可短路返回，也可禁用或乱序释放；存量 V1 插件自动参与同一链。
调用方仍须保证所有共享入口使用一致的原生 ABI。

| `CabbirdHookSpecV2.kind` | 目标字段 |
|---|---|
| `FUNCTION` | `target` 为代码入口 |
| `EXPORT` | `module_name` 与 `symbol_or_pattern` 为已加载 DLL 和导出名称 |
| `IAT` | `module_name` 为导入方（空值为主程序），`secondary_name` 为被导入 DLL，符号名或 `ordinal_or_index` 定位 IAT 槽 |
| `VTABLE_SLOT` | `target` 为对齐的函数指针变量或共享虚表槽地址 |
| `OBJECT_VTABLE` | `target` 为活对象，`ordinal_or_index` 与 `vtable_method_count` 指定影子虚表槽；保留 MSVC RTTI 头 |
| `SIGNATURE` | `module_name`、`secondary_name` 节名与 `symbol_or_pattern` 模式；额外要求 `interop-signature`，仅 Lifecycle / Worker 可创建 |

代码入口默认追踪同模块 JMP 桩和映像内的间接导入桩，遇宿主锚点或外部直接跳转时停止。
`NO_FOLLOW_JMP` 禁用规范化；`START_ENABLED` 请求创建时启用。
对象和函数指针槽必须存活到撤销成功，宿主不会覆盖已被第三方接管的槽值。
宿主保留原始序言快照，因此后续 Profile 校验不会把自身补丁误判为版本失配。
签名 v1/v3 与 layout 扫描在实时节区结果之外补查被覆盖的小窗口，并按地址去重，保留多目标冲突检测。
返回的宿主分派存根不可作为新的物理 Hook 目标，其 RX 代码页始终保持不可写。
最后一个节点退出时，宿主先恢复物理入口，再将存根改为透传到已恢复的入口，
最后在锁外确认线程 RIP 与返回栈均不再引用 trampoline，才释放后端代码。
即使回调租约因停止而被拒绝，已经开始的透传调用仍可安全返回；静止检查超时则保留 trampoline。

### C++20 封装

[`hook.hpp`](../../include/cabbird/sdk/hook.hpp) 提供 `HookProvider` 与 `Hook<Ret(Args...)>`。
工厂覆盖地址、导出、导入、函数指针变量、对象虚表和签名；返回对象不可移动，可在稳定地址上原地重新创建。

```cpp
cabbird::sdk::Hook<void(int)> hook;
void CABBIRD_CALL Detour(int value) {
    auto lease = hook.EnterCallback();
    auto next = hook.Original();
    if (!lease) { next(value); return; }
    next(value);
}
// Game/Render 不得通过签名工厂扫描，target 来自已验证兼容证据
void Install(const CabbirdHostApiV1* host, uintptr_t target) {
    cabbird::sdk::HookProvider provider(host);
    if (cabbird::sdk::Succeeded(provider.FromAddress(hook, target, &Detour, "example.update")))
        static_cast<void>(hook.Enable());
}
```

先在禁用态初始化回调所需状态，再 `Enable()`。析构自动 `Release()`，失败必须由宿主隔离该代 DLL。
`OriginalDisposeSafe()` 在释放后仍指向宿主保留的透传存根，其有效期到该进程 HookManager 销毁为止。
回调租约必须在取得它的线程按嵌套逆序归还，不能保存到任务或跨线程转移。
Scope 关闭后租约失败的 detour 只调用 `Original()`；卸载超时保留 DLL 与宿主存根，其余节点继续运行。

## 2. `cabbird.interop.patch`（v1）

| 入口 | 说明 |
|---|---|
| `apply(user, address, replacement, label, *handle)` | 改页保护后写入字节，句柄 scope 拥有 |
| `release(user, handle)` | 还原 |

与 `cabbird.core` 的 `patch_memory` 的区别：这一条**登记资源**（可被账本撤销、可在界面里看到），
`patch_memory` 是一次性写入。要做可撤销的补丁，用这个。

## 3. `cabbird.interop.signature`（v1 / v2 / v3）

| 入口 | 说明 |
|---|---|
| `resolve(user, module_name, section_name, pattern, *address)` | 在模块的某个节区里按字节模式定位地址 |

三个版本共用服务 ID 与 `interop-signature` capability，按查询的最低版本返回相应表。
版本 1 返回 `CabbirdSignatureServiceV1`；版本 2 保留 `resolve` 并增加 `resolve_layout`；
版本 3 再增加 `resolve_batch`。唯一匹配写入地址，多匹配返回 `CONFLICT`，不匹配返回 `NOT_FOUND`，
不会任取第一个地址。Lifecycle / Worker 可学习、恢复签名；Game / Render 不执行学习或文件 I/O。

### 版本 2：地址与字段布局

```c
CabbirdStatusV1 (CABBIRD_CALL *resolve_layout)(
    void* user, const CabbirdSignatureLayoutRequestV2* request,
    uintptr_t* addresses, uint32_t address_count,
    uint32_t* offsets, uint32_t offset_count);
```

各描述结构必须填写 `struct_size`，数组在同步调用期间由插件持有：

| 描述 | 内容 |
| --- | --- |
| `CabbirdSignatureFieldV2` | 字段 `id`、原指令中的 `seed_offset` 和 `alignment` |
| `CabbirdSignatureMemberV2` | `field_index`、`addend`、访问 `width`、读/写/取地址的 `access` 标志 |
| `CabbirdSignatureWitnessV2` | 函数 `id`、入口 `pattern`、成员绑定数组 |
| `CabbirdSignatureLayoutRequestV2` | 模块、节区、字段数组与函数证据数组 |

每组最多 32 个字段和 32 个函数证据。入口采用 Windows x64 调用约定，对象位于 RCX；
成员关系为“指令中的对象成员位移 = 字段偏移 + addend”。seed 只标识原始指令中的字段，
不是失败时使用的备用偏移。兼容偏移和 pattern 应从插件 Profile 加载，不在实现文件中复制常量。

该调用仅允许 Lifecycle / Worker。输出数量必须分别等于 `witness_count` 和 `field_count`，
按声明顺序返回；插件上下文有效且请求前缀、输出数量和指针有效后，失败会清零两组输出。
成功时整组发布验证过的偏移与地址；不存在的 witness 地址为 0，不贡献字段证据。
有歧义的证据返回 `CONFLICT`，缺少字段证据返回 `NOT_FOUND`，不会退回 seed。
不会返回跨 DLL 的宿主对象或句柄。

C++ 使用 [signature.hpp](../../include/cabbird/sdk/signature.hpp) 的 `FieldSeed`、`MemberUse`、
`Witness`、`LayoutSchema` 和 `ResolveLayout`。返回的 `ResolvedLayout` 归插件所有；
`address(id)` / `offset(id)` 查找不访问宿主或磁盘，未声明的 ID 抛出 `std::out_of_range`。

### 版本 3：批量签名

```c
CabbirdStatusV1 (CABBIRD_CALL *resolve_batch)(
    void* user, CabbirdStringViewV1 module_name, CabbirdStringViewV1 section_name,
    const CabbirdStringViewV1* patterns, uint32_t count,
    uint32_t* status_codes, uintptr_t* addresses);
```

在 Lifecycle / Worker 中批量解析同一模块和节区的最多 128 条签名。各项独立返回
`OK`、`NOT_FOUND` 或 `CONFLICT`；非 `OK` 项的地址为 0。输出数组由调用方持有，
原有学习和恢复规则逐项生效。

Profile SDK 的 `ProfileScanCache::Prepare(..., prefer_batch = true)` 优先使用 v3，按 128 条分组；
服务不可用或批量调用失败时清除部分结果并改用 v1。`ProfileSnapshot::Load` 的
`batch_signatures` 默认开启，可显式关闭。已知 RVA 候选继续使用 RVA 路线，不提交空 pattern，
最终结果仍须通过入口字节和唯一候选验证。

## 4. 内存：`cabbird.core`

| 入口 | 语义 |
|---|---|
| `read_memory` | 范围未提交/不可读 → `UNAVAILABLE`，**不触发访问违例** |
| `write_memory` | 仅当范围内**每一页已经可写**才写 |
| `patch_memory` | 需要时改保护、写、恢复 |

三者的划分是刻意的：只改一个数据值的插件，不应该能悄悄改写代码页。

## 5. `cabbird.unity.il2cpp`（v1）

这是**唯一**能让插件读活体 IL2CPP 类型系统的服务，也是唯一能让宿主遍历整个运行时的入口，
所以它有独立的 capability `unity-il2cpp`。

```c
typedef struct CabbirdIl2CppServiceV1 {
    uint32_t struct_size;
    uint32_t service_version;
    void* user;
    CabbirdStatusV1 (CABBIRD_CALL *with_runtime)(
        void* user, CabbirdIl2CppCallbackV1 callback, void* callback_user);
    CabbirdStatusV1 (CABBIRD_CALL *release_handles)(
        void* user, const CabbirdIl2CppGCHandleV1* handles, size_t count);
} CabbirdIl2CppServiceV1;
```

- `with_runtime` **同步**执行回调，只允许在活动 Game 帧内的 `on_update` 或
  `cabbird.game-lifecycle` 停止清理中调用；仅线程 ID 相同不足以通过域检查。
  宿主复用 `cabbird::il2cpp` 的初始化与 `ThreadScope`，不投递、不等待。
- 回调里的 `CabbirdIl2CppApiV1*` 只在本次回调内有效；**不得保存表指针，也不得在
  Render / Lifecycle 线程调用它的任何入口**。
- 对象引用若要在回调之后继续持有，必须取 GC 句柄（`il2cpp_gchandle_new`）。
- `release_handles` 只做 GC 清理，可在回调排空后的 `on_stop` 使用；它**不调用任何 Unity 方法**。

### 暴露的函数（`CabbirdIl2CppApiV1`，按头文件顺序）

域与程序集：`il2cpp_domain_get`、`il2cpp_domain_get_assemblies`、`il2cpp_assembly_get_image`、
`il2cpp_image_get_name`

类型与类：`il2cpp_class_from_name`、`il2cpp_class_get_parent`、`il2cpp_class_get_type`、
`il2cpp_class_get_field_from_name`、`il2cpp_class_get_method_from_name`、
`il2cpp_class_is_assignable_from`、`il2cpp_class_get_methods`

字段与方法：`il2cpp_field_get_type`、`il2cpp_field_get_value`、`il2cpp_method_get_param`、
`il2cpp_method_get_name`、`il2cpp_method_get_param_count`、`il2cpp_type_get_name`

对象与调用：`il2cpp_type_get_object`、`il2cpp_object_get_class`、`il2cpp_runtime_invoke`、
`il2cpp_object_unbox`

字符串与数组：`il2cpp_string_new`、`il2cpp_string_length`、`il2cpp_string_chars`、
`il2cpp_array_length`、`il2cpp_array_object_header_size`

GC 与内存：`il2cpp_gchandle_new`、`il2cpp_gchandle_get_target`、`il2cpp_gchandle_free`、
`il2cpp_free`

表尾追加：`il2cpp_field_static_get_value`、`il2cpp_field_get_flags`、
`il2cpp_method_get_return_type`、`il2cpp_method_get_flags`。既有入口顺序不变，
消费者先验证 `struct_size` 与 `api_version`；这些入口同样只在借用回调内使用。

> [!CAUTION]
> `il2cpp_class_get_methods` / `get_properties` / `get_interfaces` 这类遍历会**强制懒元数据初始化**。
> 在一个运行时并不认识的线程上调用它们，曾经真的杀掉过宿主进程（`0xC0000005`，
> 发生在 `GameAssembly.dll` 内）。这就是「IL2CPP 只能在游戏域」这条规则的来源。
> 需要遍历时使用 `cabbird.unity.dump` 服务；宿主在 Game 域采集原生快照，
> Worker 仅负责格式化和写文件，不在 Worker 线程初始化或遍历 IL2CPP。

## 6. C++ 帮助类

C++ 插件可以用 [`include/cabbird/sdk/il2cpp.hpp`](../../include/cabbird/sdk/il2cpp.hpp) 的
`cabbird::sdk::il2cpp::Context` 等封装，省掉手工取句柄与释放的样板。
它只是封装，**不改变上面的线程与生命周期规则**。

## 7. 实现位置

| 项 | 位置 |
|---|---|
| `cabbird::mem` 原始内存层 | `src/mem/` |
| `cabbird.unity.il2cpp` 的宿主实现 | `src/game/azur/azur_unity_adapter.cpp`，底层导出绑定位于 `src/mem/il2cpp.cpp` |
| hook / patch 的宿主实现 | `third_party/ABCFramework/core/hook/`、`src/plugin/` |
| signature 的宿主实现 | `src/services/signature_updater.cpp`、`src/plugin/scoped_platform_services.cpp` |

> 判断可用性请用运行时事实：`query_service` 返回 `UNAVAILABLE` 就是没有；不要根据本文档假设。
