#include "Common.hpp"
#include "ConcurrentAlloc.hpp"
#include "ObjectPool.hpp"

void alloc1() {
    for (size_t i = 0; i < 5; i++) {
        void *ptr = ConcurrentAlloc(6);
    }
}

void alloc2() {
    for (size_t i = 0; i < 5; i++) {
        void *ptr = ConcurrentAlloc(7);
    }
}

void TLSTest() {
    std::thread t1(alloc1);
    std::thread t2(alloc2);
    t1.join();
    t2.join();
}

void TestConcurrentAlloc1() {
    void *p1 = ConcurrentAlloc(6);
    void *p2 = ConcurrentAlloc(8);
    void *p3 = ConcurrentAlloc(1);
    void *p4 = ConcurrentAlloc(7);
    void *p5 = ConcurrentAlloc(8);
    void *p6 = ConcurrentAlloc(8);
    void *p7 = ConcurrentAlloc(8);
    void *p8 = ConcurrentAlloc(8);

    ConcurrentFree(p1);
    ConcurrentFree(p2);
    ConcurrentFree(p3);
    ConcurrentFree(p4);
    ConcurrentFree(p5);
    ConcurrentFree(p6);
    ConcurrentFree(p7);
    ConcurrentFree(p8);
}

void TestConcurrentAlloc2() {
    for (size_t i = 0; i < 512; ++i) {
        void *p1 = ConcurrentAlloc(6);
        std::cout << p1 << std::endl;
    }

    void *p2 = ConcurrentAlloc(8);
    std::cout << p2 << std::endl;
}

void MultiThreadAlloc1() {
    std::vector<void *> v;
    for (size_t i = 0; i < 5; i++) {
        void *ptr = ConcurrentAlloc(6);
        v.push_back(ptr);
    }
    for (auto e : v) {
        ConcurrentFree(e);
    }
}

void MultiThreadAlloc2() {
    std::vector<void *> v;
    for (size_t i = 0; i < 5; i++) {
        void *ptr = ConcurrentAlloc(7);
        v.push_back(ptr);
    }
    for (auto e : v) {
        ConcurrentFree(e);
    }
}

void TestMultiThread() {
    std::thread t1(MultiThreadAlloc1);
    std::thread t2(MultiThreadAlloc2);
    t1.join();
    t2.join();
}

void BigAlloc() {
    void *p1 = ConcurrentAlloc(257 * 1024);
    ConcurrentFree(p1);
    void *p2 = ConcurrentAlloc(129 * 4 * 1024);
    ConcurrentFree(p2);
}

int main() {
    // TestObjectPool();
    // TLSTest();
    // TestConcurrentAlloc();
    // TestConcurrentAlloc1();
    // TestMultiThread();
    BigAlloc();
    return 0;
}