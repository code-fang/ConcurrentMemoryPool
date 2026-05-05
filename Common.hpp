#pragma once

#include <assert.h>
#include <cmath>
#include <iostream>
#include <mutex>
#include <new>
#include <pthread.h>
#include <stdexcept>
#include <sys/mman.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>
#include <atomic>
#include <cstring>
#include <cassert>

#define ASSERT(expr) assert(expr)

// ⼩于等于MAX_BYTES，就找thread cache申请
// ⼤于MAX_BYTES，就直接找page cache或者系统堆申请
static const size_t MAX_BYTES = 256 * 1024;

// thread cache 和 central cache ⾃由链表哈希桶的表⼤⼩
static const size_t NFREELIST = 208;

// page cache 管理 span list 哈希表⼤⼩
static const size_t NPAGES = 129;

// 页大小转换偏移, 即⼀⻚定义为 2^12 ,也就是 4KB
static const size_t PAGE_SHIFT = 12;

#ifdef _WIN32 // windows
typedef size_t PAGE_ID;
#else // linux
typedef unsigned long long PAGE_ID;
#endif

// 获取系统页大小（通常为 4096 字节）
static size_t get_page_size() {
    static size_t page_size = sysconf(_SC_PAGESIZE);
    return page_size;
}

// 去堆上按页申请空间
inline static void *SystemAlloc(size_t kpage) {
    if (kpage == 0)
        return nullptr;
    size_t size = kpage * get_page_size();
#ifdef _WIN32
    void *raw = VirtualAlloc(nullptr, total_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
#else
    void *raw = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
    if (raw == nullptr)
        throw std::bad_alloc();
    return (char *)raw;
}

// 向堆上按页释放空间
inline static void SystemFree(void* ptr, size_t kpage) {
    if (ptr == nullptr)
        return;
    size_t size = kpage * get_page_size();
#ifdef _WIN32
    VirtualFree(ptr, 0, MEM_RELEASE);
#else
    munmap(ptr, size);
#endif
}

static void *&NextObj(void *obj) {
    return *(void **)obj;
}

// 管理切分好的小对象的自由链表
class FreeList {
  public:
    void Push(void *obj) {
        // 头插
        assert(obj);
        NextObj(obj) = _freeList;
        _freeList = obj;
        _size++;
    }

    void PushRange(void *start, void *end, size_t n) {
        NextObj(end) = _freeList;
        _freeList = start;
        _size += n;
    }

    void *Pop() {
        // 头删
        assert(_freeList);
        void *obj = _freeList;
        _freeList = NextObj(obj);
        _size--;
        return obj;
    }

    void PopRange(void *&start, void *&end, size_t n) {
        assert(n >= _size);
        start = _freeList;
        end = start;
        for (size_t i = 0; i < n - 1; ++i) {
            end = NextObj(end);
        }
        _freeList = NextObj(end);
        NextObj(end) = nullptr;
        _size -= n;
    }

    bool Empty() {
        return _freeList == nullptr;
    }

    size_t &MaxSize() {
        return _maxSize;
    }

    size_t Size() {
        return _size;
    }

  private:
    void *_freeList = nullptr;
    size_t _maxSize = 1;
    size_t _size = 0;
};

// 计算对象大小的对齐映射规则
class SizeClass {
  public:
    // 整体控制在最多 10% 左右的内碎⽚浪费
    // [1,128]            8byte对齐      freelist[0,16)
    // [128+1,1024]       16byte对齐     freelist[16,72)
    // [1024+1,8*1024]     128byte对齐    freelist[72,128)
    // [8*1024+1,64*1024]       1024byte对齐     freelist[128,184)
    // [64*1024+1,256*1024]     8*1024byte对齐   freelist[184,208)

    // 对齐大小计算子函数-普通版
    // static inline size_t _RoundUp(size_t bytes, size_t align) {
    //     size_t alignSize;
    //     if (bytes % align != 0) {
    //         alignSize = ((bytes / align) + 1) * align;
    //     } else {
    //         alignSize = bytes;
    //     }
    //     return alignSize;
    // }

    // 对齐大小计算子函数-改进版
    static inline size_t _RoundUp(size_t bytes, size_t align) {
        return (((bytes) + align - 1) & ~(align - 1));
    }

    // 对齐大小计算
    static inline size_t RoundUp(size_t bytes) {
        if (bytes <= 128) {
            return _RoundUp(bytes, 8);
        } else if (bytes <= 1024) {
            return _RoundUp(bytes, 16);
        } else if (bytes <= 8 * 1024) {
            return _RoundUp(bytes, 128);
        } else if (bytes <= 64 * 1024) {
            return _RoundUp(bytes, 1024);
        } else if (bytes <= 256 * 1024) {
            return _RoundUp(bytes, 4 * 1024);
        } else {
            return _RoundUp(bytes, 1 << PAGE_SHIFT);
        }
        return -1;
    }

    // 计算映射的哪⼀个⾃由链表桶子函数-普通版
    // static inline size_t _Index(size_t bytes, size_t align_shift) {
    //     if (bytes % align_shift == 0) {
    //         return bytes / align_shift - 1;
    //     } else {
    //         return bytes / align_shift;
    //     }
    // }

    // 计算映射的哪⼀个⾃由链表桶子函数-改进版
    static inline size_t _Index(size_t bytes, size_t align_shift) {
        return ((bytes + (1 << align_shift) - 1) >> align_shift) - 1;
    }

    // 计算映射的哪⼀个⾃由链表桶
    static inline size_t Index(size_t bytes) {
        assert(bytes <= MAX_BYTES);
        // 每个区间有多少个链
        static int group_array[4] = {16, 56, 56, 56};
        if (bytes <= 128) {
            return _Index(bytes, 3);
        } else if (bytes <= 1024) {
            return _Index(bytes - 128, 4) + group_array[0];
        } else if (bytes <= 8 * 1024) {
            return _Index(bytes - 1024, 7) + group_array[1] + group_array[0];
        } else if (bytes <= 64 * 1024) {
            return _Index(bytes - 8 * 1024, 10) + group_array[2] +
                   group_array[1] + group_array[0];
        } else if (bytes <= 256 * 1024) {
            return _Index(bytes - 64 * 1024, 13) + group_array[3] +
                   group_array[2] + group_array[1] + group_array[0];
        } else {
            assert(false);
        }
        return -1;
    }

    // ⼀次 thread cache 从 central cache 获取多少个
    static size_t NumMoveSize(size_t size) {
        if (size == 0)
            return 0;
        // [2, 512]，⼀次批量移动多少个对象的(慢启动)上限值
        // 小对象⼀次批量上限高
        // 大对象⼀次批量上限低
        int num = MAX_BYTES / size;
        if (num < 2)
            num = 2;
        if (num > 512)
            num = 512;
        return num;
    }

    // 计算⼀次向系统获取⼏个⻚
    static size_t NumMovePage(size_t size) {
        size_t num = NumMoveSize(size);
        size_t npage = num * size;
        npage >>= PAGE_SHIFT;
        if (npage == 0)
            npage = 1;
        return npage;
    }
};

// 管理以页为单位的大块内存
// 管理多个连续⻚⼤块内存跨度结构
struct Span {
    PAGE_ID _pageId = 0;       // ⼤块内存起始⻚的⻚号
    size_t _n = 0;             // ⻚的数量
    Span *_next = nullptr;     // 双向链表的结构
    Span *_prev = nullptr;     // 双向链表的结构
    size_t _useCount = 0;      // 切好的小块内存，分配给thread cache的计数
    void *_freeList = nullptr; // 切好的小块内存的自由链表
    bool _isUse = false;       // 当前span是否被使用
    size_t _objSize = 0;       // 切好的小对象的大小
};

// 带有头节点的双向循环链表
class SpanList {
  public:
    std::mutex _mtx; // 桶锁

    SpanList() {
        _head = new Span;
        _head->_next = _head;
        _head->_prev = _head;
    }

    Span *Begin() {
        return _head->_next;
    }

    Span *End() {
        return _head;
    }

    bool Empty() {
        return _head->_next == _head;
    }

    // 双向链表指定位置插入
    void Insert(Span *pos, Span *newSpan) {
        assert(pos);
        assert(newSpan);
        Span *prev = pos->_prev;
        prev->_next = newSpan;
        newSpan->_prev = prev;
        newSpan->_next = pos;
        pos->_prev = newSpan;
    }

    // 双向链表指定位置删除
    void Erase(Span *pos) {
        assert(pos);
        assert(pos != _head);
        Span *prev = pos->_prev;
        prev->_next = pos->_next;
        pos->_next->_prev = prev;
        // 不要删除pos，因为后面还要使用
        // delete pos;
        // pos = nullptr;
    }

    void PushFront(Span *span) {
        Insert(Begin(), span);
    }

    Span *PopFront() {
        Span *front = _head->_next;
        Erase(front);
        return front;
    }

  private:
    Span *_head;
};