#pragma once

#include "Common.hpp"

class ThreadCache {
  public:
    void *Allocate(size_t size);                            // 申请内存对象
    void Deallocate(void *ptr, size_t size);                // 释放内存对象
    void *FetchFromCentralCache(size_t index, size_t size); // 从central cache获取对象
    void ListTooLong(FreeList &list, size_t size);          // 链表过⻓时，回收内存到central cache
  private:
    FreeList _freeLists[NFREELIST];
};

// TLS:thread local storage
// windows和Linux各自提供相关标准库，
// 允许每个线程拥有属于自己的全局变量，各个线程之间互不影响
static __thread ThreadCache *pTLSThreadCache = nullptr;