#include "ThreadCache.hpp"
#include "CentralCache.hpp"

void *ThreadCache::Allocate(size_t size) {
    assert(size <= MAX_BYTES);
    size_t index = SizeClass::Index(size);
    size_t alignSize = SizeClass::RoundUp(size);
    if (!_freeLists[index].Empty()) {
        return _freeLists[index].Pop();
    } else {
        return FetchFromCentralCache(index, alignSize);
    }
}

void ThreadCache::Deallocate(void *ptr, size_t size) {
    assert(ptr);
    assert(size <= MAX_BYTES);
    // 找到对应的链表桶，将对象插入
    size_t index = SizeClass::Index(size);
    _freeLists[index].Push(ptr);
    // 当链表长度大于一次批量申请的内存时，
    // 从thread cache归还给central cache
    if (_freeLists[index].Size() >= _freeLists[index].MaxSize()) {
        ListTooLong(_freeLists[index], size);
    }
}

void *ThreadCache::FetchFromCentralCache(size_t index, size_t size) {
    // 慢开始调节算法
    // 最开始不会一次性向central cache要太多
    // 但是后面如果一直有size大小的内存需求，batchNum就会一直增长直到上限
    // 并且size越大，一次向central cache要的batchNum就越少
    size_t batchNum = std::min(_freeLists[index].MaxSize(), SizeClass::NumMoveSize(size));
    if (batchNum == _freeLists[index].MaxSize()) {
        _freeLists[index].MaxSize() += 1;
    }
    void *start = nullptr;
    void *end = nullptr;
    size_t actualNum = CentralCache::GetInstance()->FetchRangeObj(start, end, batchNum, size);
    assert(actualNum > 0);
    if (actualNum == 1) {
        assert(start == end);
        return start;
    } else {
        _freeLists[index].PushRange(NextObj(start), end, actualNum - 1);
        return start;
    }
}

void ThreadCache::ListTooLong(FreeList &list, size_t size) {
    void *start = nullptr;
    void *end = nullptr;
    list.PopRange(start, end, list.MaxSize());
    CentralCache::GetInstance()->ReleaseListToSpans(start, size);
}