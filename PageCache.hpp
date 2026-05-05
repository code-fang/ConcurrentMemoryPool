#pragma once

#include "Common.hpp"
#include "ObjectPool.hpp"
#include "Pagemap.hpp"

// 单例模式
class PageCache {
  public:
    std::mutex _pageMtx;

    static PageCache *GetInstance() {
        return &_sInst;
    }

    Span *NewSpan(size_t k);                 // 获取一个k页的span
    Span *MapObjectToSpan(void *obj);        // 获取从对象到span的映射
    void ReleaseSpanToPageCache(Span *span); // 对span前后的页尝试进行合并，缓解内存碎片-外碎片问题

  private:
    SpanList _spanLists[NPAGES];
    std::unordered_map<PAGE_ID, Span *> _idSpanMap;
    // TCMalloc_PageMap1<32 - PAGE_SHIFT> _idSpanMap;
    ObjectPool<Span> _spanPool;

  private:
    PageCache() {}
    PageCache(const PageCache &) = delete;
    static PageCache _sInst;
};