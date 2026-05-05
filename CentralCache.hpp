#pragma once

#include "Common.hpp"

// 单例模式
class CentralCache {
  public:
    static CentralCache *GetInstance() {
        return &_sInst;
    }
    Span *GetOneSpan(SpanList &list, size_t byte_size);                           // 获取⼀个⾮空的span
    size_t FetchRangeObj(void *&start, void *&end, size_t batchNum, size_t size); // 从central cache获取⼀定数量的对象给thread cache
    void ReleaseListToSpans(void *start, size_t byte_size);                       // 将⼀定数量的对象释放到span

  private:
    SpanList _spanLists[NFREELIST];

  private:
    CentralCache() {}
    CentralCache(const CentralCache &) = delete;
    static CentralCache _sInst;
};