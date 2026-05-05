test:Test.cpp ThreadCache.cpp CentralCache.cpp PageCache.cpp
	g++ -o test -g Test.cpp ThreadCache.cpp CentralCache.cpp PageCache.cpp
benchmark:Benchmark.cpp ThreadCache.cpp CentralCache.cpp PageCache.cpp
	g++ -o benchmark -g Benchmark.cpp ThreadCache.cpp CentralCache.cpp PageCache.cpp
.PHONY:clean
clean:
	rm -f test benchmark