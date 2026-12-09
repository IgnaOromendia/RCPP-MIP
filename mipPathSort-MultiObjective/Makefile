ROOT := ..

CXX = g++
PKG_CONFIG ?= pkg-config
PYTHON ?= python3
CPLEX_DIR ?= /Applications/CPLEX_Studio2211
CPLEX_PLATFORM ?= arm64_osx
CPLEX_INC = -isystem $(CPLEX_DIR)/cplex/include \
            -isystem $(CPLEX_DIR)/concert/include
CPLEX_LIB = -L$(CPLEX_DIR)/cplex/lib/$(CPLEX_PLATFORM)/static_pic \
            -L$(CPLEX_DIR)/concert/lib/$(CPLEX_PLATFORM)/static_pic
GLIB_CFLAGS = $(shell $(PKG_CONFIG) --cflags glib-2.0)
GLIB_LIBS = $(shell $(PKG_CONFIG) --libs glib-2.0)
CPPFLAGS += -DNDEBUG -DIL_STD $(CPLEX_INC) $(GLIB_CFLAGS) -Ilib \
            -I$(ROOT)/cplexSolver/lib -I$(ROOT)/mipBestPathSolver/lib \
            -I$(ROOT)/mipBestClusterPathSolver/lib
CXXFLAGS ?= -O3 -std=c++17 -fPIC -fexceptions
LDLIBS += -lilocplex -lconcert -lcplex $(GLIB_LIBS) -lm -lpthread

OBJDIR ?= $(ROOT)/build
BIN ?= $(OBJDIR)/MultiObjectivePathExec
COMPONENT_OBJDIR := $(OBJDIR)/mipPathSort-MultiObjective

SRCS := $(wildcard $(ROOT)/cplexSolver/src/*.cpp \
             $(ROOT)/mipBestPathSolver/src/constraints/*.cpp \
             $(ROOT)/mipBestPathSolver/src/graph/*.cpp \
             $(ROOT)/mipBestPathSolver/src/io/*.cpp \
             $(ROOT)/mipBestPathSolver/src/model/*.cpp \
             $(ROOT)/mipBestPathSolver/src/util/*.cpp \
             $(ROOT)/mipPathSort-MultiObjective/src/io/*.cpp) \
        $(ROOT)/mipBestClusterPathSolver/src/model/BestClusterPathSolver.cpp \
        $(ROOT)/mipPathSort-MultiObjective/src/main.cpp
OBJ := $(patsubst $(ROOT)/%.cpp,$(COMPONENT_OBJDIR)/%.o,$(SRCS))

.PHONY: all clean test

all: $(BIN)

$(BIN): $(OBJ)
	mkdir -p $(@D)
	$(CXX) $(LDFLAGS) $(CPLEX_LIB) $^ $(LDLIBS) -o $@

$(COMPONENT_OBJDIR)/%.o: $(ROOT)/%.cpp
	mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

clean:
	$(RM) -r $(COMPONENT_OBJDIR)
	$(RM) $(BIN)

test: $(BIN)
	$(PYTHON) $(ROOT)/tests/multi_objective_export_test.py --solver $(BIN)

-include $(OBJ:.o=.d)
