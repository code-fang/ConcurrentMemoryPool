ConcurrentMemoryPool 说明文档
============================

一、项目简介
------------

ConcurrentMemoryPool 是一个参考 tcmalloc 思路实现的并发内存池。项目目标是减少频繁 malloc/free 带来的系统调用、锁竞争和内存碎片问题，尤其适合多线程环境下的小对象高频申请和释放场景。

整体采用三层缓存结构：

1. ThreadCache：线程本地缓存，每个线程拥有自己的自由链表，分配小对象时通常无需加锁。
2. CentralCache：中心缓存，负责在线程缓存之间调度小对象内存块，并以 size class 为粒度加锁。
3. PageCache：页缓存，负责向操作系统申请大块连续页，并管理 span 的切分、映射和合并。

对外主要接口位于 ConcurrentAlloc.hpp：

    void* ConcurrentAlloc(size_t size);
    void  ConcurrentFree(void* ptr);


二、目录结构
------------

    Common.hpp              公共定义、SizeClass、FreeList、Span、SpanList、系统页申请接口
    ConcurrentAlloc.hpp     对外分配和释放接口
    ThreadCache.hpp/.cpp    线程本地缓存
    CentralCache.hpp/.cpp   中心缓存
    PageCache.hpp/.cpp      页缓存
    ObjectPool.hpp          定长对象池，用于管理 ThreadCache、Span 等内部对象
    Pagemap.hpp             页号到 Span 的映射结构，当前 PageCache 实际使用 unordered_map
    Test.cpp                功能测试入口
    Benchmark.cpp           与 malloc/free 的简单性能对比测试
    Makefile                Linux/g++ 编译脚本


三、核心常量
------------

    MAX_BYTES  = 256 * 1024
        小于等于 256KB 的请求走 ThreadCache/CentralCache/PageCache 的小对象路径。
        大于 256KB 的请求直接走 PageCache 的大对象路径。

    NFREELIST = 208
        ThreadCache 和 CentralCache 中 size class 自由链表的数量。

    NPAGES = 129
        PageCache 管理 1 到 128 页的 span 链表。

    PAGE_SHIFT = 12
        页大小按 2^12 计算，即 4KB。


四、内存对齐与 size class
-------------------------

SizeClass 负责把用户申请的字节数向上对齐，并映射到对应的自由链表下标。

对齐规则如下：

    [1, 128]             按 8 字节对齐
    [129, 1024]          按 16 字节对齐
    [1025, 8KB]          按 128 字节对齐
    [8KB+1, 64KB]        按 1024 字节对齐
    [64KB+1, 256KB]      按 4KB 字节对齐
    大于 256KB           按页大小对齐

这样做的目的是减少 size class 数量，同时把内部碎片控制在较低水平。


五、分配流程
------------

1. 小对象分配：size <= 256KB

    ConcurrentAlloc(size)
        -> 获取当前线程的 ThreadCache
        -> 根据 size 计算 size class 下标
        -> 如果 ThreadCache 对应自由链表非空，直接 Pop 返回
        -> 如果为空，批量向 CentralCache 申请
        -> CentralCache 从某个 Span 的自由链表中切出一批对象
        -> 若 CentralCache 没有可用 Span，则向 PageCache 申请新的 Span
        -> PageCache 必要时向操作系统申请 128 页大块内存，再切分给 CentralCache

ThreadCache 使用 TLS，每个线程有独立的 ThreadCache，因此小对象命中本地缓存时不需要加锁。

2. 大对象分配：size > 256KB

    ConcurrentAlloc(size)
        -> 按页对齐 size
        -> 计算需要的页数 kpage
        -> 直接向 PageCache 申请 kpage 页的 Span
        -> 返回 Span 起始地址

大对象不会切成小块放入 ThreadCache，而是以 Span 为单位管理。


六、释放流程
------------

1. ConcurrentFree(ptr) 首先通过 PageCache::MapObjectToSpan(ptr) 找到 ptr 所属的 Span。
2. 根据 Span::_objSize 判断原始对象大小。
3. 小对象释放回当前线程的 ThreadCache。
4. 当 ThreadCache 某个自由链表过长时，批量归还给 CentralCache。
5. CentralCache 收回小对象后更新 Span::_useCount。
6. 如果某个 Span 切出的所有小对象都被归还，则把整个 Span 还给 PageCache。
7. PageCache 尝试和前后相邻空闲 Span 合并，减少外部碎片。
8. 大对象直接归还给 PageCache；超过 128 页的大 Span 会直接释放给操作系统。


七、并发设计
------------

1. ThreadCache

    每个线程通过 TLS 保存自己的 ThreadCache 指针：

        static __thread ThreadCache* pTLSThreadCache = nullptr;

    小对象在 ThreadCache 命中时无锁分配和释放。

2. CentralCache

    CentralCache 按 size class 维护 SpanList。
    每个 SpanList 自带 mutex，因此不同 size class 之间可以并发访问。

3. PageCache

    PageCache 是全局单例，使用 _pageMtx 保护页级 Span 的申请、切分、映射和合并。


八、主要数据结构
----------------

1. FreeList

    管理已经切分好的小对象单链表，支持单个对象 Push/Pop 和批量 PushRange/PopRange。

2. Span

    表示一段连续页：

        _pageId     起始页号
        _n          页数
        _freeList   切分后小对象自由链表
        _useCount   已经分配给 ThreadCache 的小对象数量
        _isUse      当前 Span 是否正在被使用
        _objSize    Span 内小对象大小

3. SpanList

    带头结点的双向循环链表，用于 PageCache 和 CentralCache 管理 Span。

4. ObjectPool<T>

    简单定长对象池，用于复用 ThreadCache、Span 等内部管理对象，减少内部元数据频繁 new/delete。


九、编译与运行
--------------

当前 Makefile 使用 g++，并依赖 Linux/Unix 风格接口，例如 mmap、munmap、sysconf 和 __thread。

编译功能测试：

    make test

运行功能测试：

    ./test

编译性能测试：

    make benchmark

运行性能测试：

    ./benchmark

清理生成文件：

    make clean

如果手动编译，可以使用：

    g++ -o test -g Test.cpp ThreadCache.cpp CentralCache.cpp PageCache.cpp
    g++ -o benchmark -g Benchmark.cpp ThreadCache.cpp CentralCache.cpp PageCache.cpp


十、测试说明
------------

Test.cpp 中包含以下测试函数：

    TLSTest()
        简单验证多线程下每个线程拥有独立 ThreadCache。

    TestConcurrentAlloc1()
        验证多个小对象申请和释放。

    TestConcurrentAlloc2()
        连续申请多个小对象，观察地址分配情况。

    TestMultiThread()
        多线程申请和释放小对象。

    BigAlloc()
        验证大对象直接走 PageCache 的申请和释放流程。

main 函数当前默认运行 BigAlloc()。

Benchmark.cpp 会分别测试 ConcurrentAlloc/ConcurrentFree 和 malloc/free 在多线程、多轮次下的耗时，并输出简单对比结果。


十一、实现亮点
--------------

1. 模仿 tcmalloc 的三层缓存结构，减少全局锁竞争。
2. 小对象优先从线程本地 ThreadCache 分配，命中时路径短、无锁。
3. ThreadCache 与 CentralCache 之间批量移动对象，降低频繁加锁和跨层访问成本。
4. PageCache 以页为单位管理 Span，支持切分和相邻空闲 Span 合并。
5. 使用页号到 Span 的映射，释放时可以通过对象地址快速找到所属 Span。
6. 使用 SizeClass 控制对齐和自由链表数量，在性能和内部碎片之间做折中。


十二、注意事项
--------------

1. 项目当前更适合在 Linux/g++ 环境下编译运行。
2. Common.hpp 中虽然保留了 _WIN32 分支，但当前代码未包含 Windows 下 VirtualAlloc/VirtualFree 所需头文件，Makefile 也不是 Windows 原生构建脚本。
3. 当前实现是学习型内存池，并未完整覆盖工业级 tcmalloc 的所有安全检查、统计、调试、回收策略和跨平台细节。
4. ConcurrentFree(ptr) 依赖 PageCache 中的地址到 Span 映射，因此传入的 ptr 必须来自 ConcurrentAlloc。
5. 用户申请的内存不会自动调用对象构造和析构函数；如果要管理 C++ 对象，需要在外层配合 placement new 和显式析构。


十三、使用示例
--------------

    #include "ConcurrentAlloc.hpp"

    int main()
    {
        void* p = ConcurrentAlloc(64);

        // 使用 p 指向的 64 字节内存

        ConcurrentFree(p);
        return 0;
    }

如果要为对象申请内存：

    struct Node
    {
        int value;
        Node* next;
    };

    void* mem = ConcurrentAlloc(sizeof(Node));
    Node* node = new (mem) Node{1, nullptr};

    node->~Node();
    ConcurrentFree(node);


十四、整体调用关系
------------------

    小对象：

        ConcurrentAlloc
            -> ThreadCache::Allocate
            -> ThreadCache::FetchFromCentralCache
            -> CentralCache::FetchRangeObj
            -> CentralCache::GetOneSpan
            -> PageCache::NewSpan
            -> SystemAlloc

    小对象释放：

        ConcurrentFree
            -> PageCache::MapObjectToSpan
            -> ThreadCache::Deallocate
            -> ThreadCache::ListTooLong
            -> CentralCache::ReleaseListToSpans
            -> PageCache::ReleaseSpanToPageCache

    大对象：

        ConcurrentAlloc
            -> PageCache::NewSpan
            -> SystemAlloc

        ConcurrentFree
            -> PageCache::ReleaseSpanToPageCache
            -> SystemFree

