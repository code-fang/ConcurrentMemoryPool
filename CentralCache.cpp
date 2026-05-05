#include "CentralCache.hpp"
#include "PageCache.hpp"

CentralCache CentralCache::_sInst;

Span *CentralCache::GetOneSpan(SpanList &list, size_t size) {
    // 查看当前的spanlist中是否还有未分配对象的span
    Span *it = list.Begin();
    while (it != list.End()) {
        if (it->_freeList != nullptr) {
            return it;
        } else {
            it = it->_next;
        }
    }

    // 先将central cache的桶锁解掉
    // 这样如果其他线程释放内存对象回来，不会阻塞
    list._mtx.unlock();

    // 没有空闲span，找page cache要
    PageCache::GetInstance()->_pageMtx.lock();
    Span *span = PageCache::GetInstance()->NewSpan(SizeClass::NumMovePage(size));
    span->_isUse = true;
    span->_objSize = size;
    PageCache::GetInstance()->_pageMtx.unlock();

    char *start = (char *)(span->_pageId << PAGE_SHIFT); // 计算span的大块内存的起始地址
    size_t bytes = span->_n << PAGE_SHIFT;               // 计算span的大块内存的字节数
    char *end = start + bytes;
    // 使用尾插法，将大块内存切成自由链表连接起来
    // 1.先切下第一块，用作头
    span->_freeList = start;
    start += size;
    void *tail = span->_freeList;
    // 2.继续向后切分
    while (start < end) {
        NextObj(tail) = start;
        tail = NextObj(tail);
        start += size;
    }
    NextObj(tail) = nullptr;
    // 切好span，需要挂到桶中时，再进行加锁
    list._mtx.lock();
    list.PushFront(span);
    return span;
}

size_t CentralCache::FetchRangeObj(void *&start, void *&end, size_t batchNum, size_t size) {
    size_t index = SizeClass::Index(size);
    _spanLists[index]._mtx.lock();
    Span *span = GetOneSpan(_spanLists[index], size);
    assert(span);
    assert(span->_freeList);
    // 从span处获取batchNum个对象
    // 如果不够batchNum个，有多少拿多少
    start = span->_freeList;
    end = start;
    size_t i = 0;
    size_t actualNum = 1;
    while (i < batchNum - 1 && NextObj(end) != nullptr) {
        end = NextObj(end);
        ++i;
        ++actualNum;
    }
    span->_useCount += actualNum;
    span->_freeList = NextObj(end);
    NextObj(end) = nullptr;
    _spanLists[index]._mtx.unlock();
    return actualNum;
}

void CentralCache::ReleaseListToSpans(void *start, size_t size) {
    size_t index = SizeClass::Index(size);
    _spanLists[index]._mtx.lock();
    while (start) {
        void *next = NextObj(start);
        Span *span = PageCache::GetInstance()->MapObjectToSpan(start);
        NextObj(start) = span->_freeList;
        span->_freeList = start;
        span->_useCount--;
        // span切分出去的所有小块全部归还
        // 可以尝试回收给page cache
        if (span->_useCount == 0) {
            _spanLists[index].Erase(span);
            span->_freeList = nullptr;
            span->_next = nullptr;
            span->_prev = nullptr;
            _spanLists[index]._mtx.unlock();
            PageCache::GetInstance()->_pageMtx.lock();
            PageCache::GetInstance()->ReleaseSpanToPageCache(span);
            PageCache::GetInstance()->_pageMtx.unlock();
            _spanLists[index]._mtx.lock();
        }
        start = next;
    }
    _spanLists[index]._mtx.unlock();
}