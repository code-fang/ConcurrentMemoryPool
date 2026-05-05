#include "PageCache.hpp"

PageCache PageCache::_sInst;

Span *PageCache::NewSpan(size_t k) {
    assert(k > 0);
    // 大于128页的span直接向堆申请
    if (k > NPAGES - 1) {
        void *ptr = SystemAlloc(k);
        // Span *span = new Span;
        Span *span = _spanPool.New();
        span->_pageId = (PAGE_ID)ptr >> PAGE_SHIFT;
        span->_n = k;
        _idSpanMap[span->_pageId] = span;
        // _idSpanMap.set(span->_pageId, span);
        return span;
    }
    // 先检查第k个桶里有没有span
    if (!_spanLists[k].Empty()) {
        Span *kSpan = _spanLists[k].PopFront();
        // 记录大页内存都分到哪个span中
        for (PAGE_ID i = 0; i < kSpan->_n; ++i) {
            _idSpanMap[kSpan->_pageId + i] = kSpan;
            // _idSpanMap.set(kSpan->_pageId + i, kSpan);
        }
        return kSpan;
    }
    // 检查一下后面的桶里有没有span，
    // 若有，进行切分
    // n = k + (n-k)
    for (size_t i = k + 1; i < NPAGES; ++i) {
        if (!_spanLists[i].Empty()) {
            Span *nSpan = _spanLists[i].PopFront();
            // Span *kSpan = new Span;
            Span *kSpan = _spanPool.New();
            // 在nSpan的头部切下k页
            kSpan->_pageId = nSpan->_pageId;
            kSpan->_n = k;
            nSpan->_pageId += k;
            nSpan->_n -= k;
            // 将nSpan剩余部分挂在n-k位置
            _spanLists[nSpan->_n].PushFront(nSpan);
            // 记录nSpan的首尾页号与nSpan的映射
            // 方便page cache回收内存时进行的合并查找
            _idSpanMap[nSpan->_pageId] = nSpan;
            _idSpanMap[nSpan->_pageId + nSpan->_n - 1] = nSpan;
            // _idSpanMap.set(nSpan->_pageId, nSpan);
            // _idSpanMap.set(nSpan->_pageId + nSpan->_n - 1, nSpan);
            // 记录大页内存都分到哪个span中
            for (PAGE_ID i = 0; i < kSpan->_n; ++i) {
                _idSpanMap[kSpan->_pageId + i] = kSpan;
                // _idSpanMap.set(kSpan->_pageId + i, kSpan);
            }
            return kSpan;
        }
    }
    // 后面的桶里没有span
    // 需要在堆中获得128页的span
    // Span *bigSpan = new Span;
    Span *bigSpan = _spanPool.New();
    void *ptr = SystemAlloc(NPAGES - 1);
    bigSpan->_pageId = (PAGE_ID)ptr >> PAGE_SHIFT;
    bigSpan->_n = NPAGES - 1;
    _spanLists[bigSpan->_n].PushFront(bigSpan);
    return NewSpan(k);
}

Span *PageCache::MapObjectToSpan(void *obj) {
    PAGE_ID id = (PAGE_ID)obj >> PAGE_SHIFT;
    std::unique_lock<std::mutex> lock(_pageMtx);
    auto ret = _idSpanMap.find(id);
    if (ret != _idSpanMap.end()) {
        return ret->second;
    } else {
        assert(false);
        return nullptr;
    }
    // auto ret = (Span *)_idSpanMap.get(id);
    // assert(ret != nullptr);
    // return ret;
}

void PageCache::ReleaseSpanToPageCache(Span *span) {
    // 大于128页的span直接还给堆
    if (span->_n > NPAGES - 1) {
        void *ptr = (void *)(span->_pageId << PAGE_SHIFT);
        SystemFree(ptr, span->_n);
        // delete span;
        _spanPool.Delete(span);
        return;
    }
    // 向前合并
    while (1) {
        PAGE_ID prevId = span->_pageId - 1;
        // auto ret = (Span *)_idSpanMap.get(prevId);
        // if (ret == nullptr) {
        //     break;
        // }
        auto ret = _idSpanMap.find(prevId);
        // 前面的页号没有了，不进行合并
        if (ret == _idSpanMap.end()) {
            break;
        }
        // 前面相邻页的span正在被使用
        Span *prevspan = ret->second;
        if (prevspan->_isUse == true) {
            break;
        }
        // 将要合并出一个超过128页的span
        // 无法管理，不进行合并
        if (prevspan->_n + span->_n > NPAGES - 1) {
            break;
        }
        // 合并操作
        span->_pageId = prevspan->_pageId;
        span->_n += prevspan->_n;
        _spanLists[prevspan->_n].Erase(prevspan);
        // delete prevspan;
        _spanPool.Delete(prevspan);
    }
    // 向后合并(逻辑与向前合并相同)
    while (1) {
        PAGE_ID nextId = span->_pageId + span->_n;
        // auto ret = (Span *)_idSpanMap.get(nextId);
        // if (ret == nullptr) {
        //     break;
        // }
        auto ret = _idSpanMap.find(nextId);
        // 后面的页号没有了，不进行合并
        if (ret == _idSpanMap.end()) {
            break;
        }
        // 后面相邻页的span正在被使用
        Span *nextspan = ret->second;
        if (nextspan->_isUse == true) {
            break;
        }
        // 将要合并出一个超过128页的span
        // 无法管理，不进行合并
        if (nextspan->_n + span->_n > NPAGES - 1) {
            break;
        }
        // 合并操作
        // span->_pageId = nextspan->_pageId;   无需进行起始页号改变
        span->_n += nextspan->_n;
        _spanLists[nextspan->_n].Erase(nextspan);
        // delete nextspan;
        _spanPool.Delete(nextspan);
    }
    _spanLists[span->_n].PushFront(span);
    span->_isUse = false;
    _idSpanMap[span->_pageId] = span;
    _idSpanMap[span->_pageId + span->_n - 1] = span;
    // _idSpanMap.set(span->_pageId, span);
    // _idSpanMap.set(span->_pageId + span->_n - 1, span);
}