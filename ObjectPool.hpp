#pragma once

#include "Common.hpp"

template <class T>
class ObjectPool {
  public:
    T *New() {
        T *obj = nullptr;
        // 优先利用还回来的内存块
        if (_freeList) {
            void *next = *((void **)_freeList);
            obj = (T *)_freeList;
            _freeList = next;
        } else {
            // 剩余空间大小不够分配，重新开辟大块空间
            if (_remainBytes < sizeof(T)) {
                _remainBytes = 128 * 1024;
                // _memory = (char *)malloc(128 * 1024);
                _memory = (char *)SystemAlloc(_remainBytes);
                if (_memory == nullptr) {
                    throw std::bad_alloc();
                }
            }
            obj = (T *)_memory;
            // 防止类T空间过小，存不下下一个指针
            size_t objSize = sizeof(T) < sizeof(void *) ? sizeof(void *) : sizeof(T);
            _memory += objSize;
            _remainBytes -= objSize;
        }

        // 定位new，显式调用T的构造函数初始化
        new (obj) T;

        return obj;
    }

    void Delete(T *obj) {

        // 显式调用析构函数清理对象
        obj->~T();

        if (_freeList == nullptr) {
            _freeList = obj;
            *(void **)obj = nullptr; // 关键点
        } else {
            *(void **)obj = _freeList;
            _freeList = obj;
        }
    }

  private:
    char *_memory = nullptr;   // 指向大块内存的指针
    size_t _remainBytes = 0;   // 大块内存在切分过程中剩余字节数
    void *_freeList = nullptr; // 还回来过程中链接的自由链表的头指针
};

// // 测试代码
// struct TreeNode {
//     int _val;
//     TreeNode *_left;
//     TreeNode *_right;
//     TreeNode()
//         : _val(0), _left(nullptr), _right(nullptr) {}
// };
// void TestObjectPool() {
//     // 申请释放的轮次
//     const size_t Rounds = 5;

//     // 每轮申请释放多少次
//     const size_t N = 1000000;

//     // 原始耗时
//     std::vector<TreeNode *> v1;
//     v1.reserve(N);
//     size_t begin1 = clock();
//     for (size_t j = 0; j < Rounds; ++j) {
//         for (int i = 0; i < N; ++i) {
//             v1.push_back(new TreeNode);
//         }
//         for (int i = 0; i < N; ++i) {
//             delete v1[i];
//         }
//         v1.clear();
//     }
//     size_t end1 = clock();

//     // 改进耗时
//     std::vector<TreeNode *> v2;
//     v2.reserve(N);
//     ObjectPool<TreeNode> TNPool;
//     size_t begin2 = clock();
//     for (size_t j = 0; j < Rounds; ++j) {
//         for (int i = 0; i < N; ++i) {
//             v2.push_back(TNPool.New());
//         }
//         for (int i = 0; i < 100000; ++i) {
//             TNPool.Delete(v2[i]);
//         }
//         v2.clear();
//     }
//     size_t end2 = clock();

//     std::cout << "new cost time:" << end1 - begin1 << std::endl;
//     std::cout << "object pool cost time:" << end2 - begin2 << std::endl;
// }