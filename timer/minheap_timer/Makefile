CXX32 = g++ -m32
CXX64 = g++ -m64


export make_basedir = .
export other_dir = ../../

CXXFLAG = -g -Wall -std=c++17 -fsanitize=address
LINK_CXXFLAG = $(CXXFLAG) -Wl,-rpath,-Wl,-rpath, -pthread
INCLUDE = -I$(make_basedir) -I$(other_dir) -I../../third_party/spdlog/include


#src_biz := $(wildcard *.cc)
src_biz := minheap_timer.cc
src_biz += timer_test.cc
src_biz += ../../common/util.cc

SRCS=$(src_biz)
OBJ_BIZ = $(patsubst %.c, %.o, $(src_biz:.cc=.o))

.SUFFIXES: .o .cc .c .d

OBJS=$(SRCS:.cc=.o)

.PHONY: all clean
%.o : %.cc
	$(CXX64) $(CXXFLAG) $(INCLUDE) -Wno-deprecated -c -o $@ $<


PROGRAM=exe_timer_test

all: $(PROGRAM)

$(PROGRAM): $(OBJ_BIZ)
	$(CXX64) -o $@ $(LINK_CXXFLAG) $^ 


clean:
	rm -f *.o $(OBJ_BIZ)
	rm -f *.d
	rm -f $(PROGRAM)
