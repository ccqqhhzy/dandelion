
CC = g++
CPPFLAGS = -g -Wall -std=c++17 -DOPT_FPU_MXCSR 


SRV = exe_test
OBJ = test.o coroutine.o scheduler.o swap.o stack_expansion.o ../common/util.o 

SRC = $(OBJ:.o=.cc)
SRC := ../coroutine/swap.S

EXE_INCLUDE = -I/usr/local/include -I. -I.. -I../third_party/spdlog/include \

EXE_LOAD = -L/usr/local/bin -L/usr/bin -L .. -L ../business \
	-L/usr/local/bin/lib -L/usr/local/lib -pthread


all: $(SRV) $(CLI) $(CC_CLI)
$(SRV):$(OBJ)
	$(CC) $(CPPFLAGS) $(EXE_INCLUDE) -o $@ $^ $(EXE_LOAD)

%.o: %.cc
	$(CC) $(CPPFLAGS) $(EXE_INCLUDE) -c -o $@ $<
%.o:%.S
	$(CC) $(CPPFLAGS) $(EXE_INCLUDE) -c -o $@ $<
../coroutine/scheduler.o: ../coroutine/scheduler.cc ../coroutine/coroutine.cc
	$(CC) $(CPPFLAGS) $(EXE_INCLUDE) -c -o $@ $<

clean:
	rm -f $(SRV)
	rm -f $(OBJ)
