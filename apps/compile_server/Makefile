compile_server:app/compile_server.cc
	g++ -o $@ $^ -Icore -std=c++11 -ljsoncpp -lpthread
.PHONY:clean
clean:
	rm -f compile_server