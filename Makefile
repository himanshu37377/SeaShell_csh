CXX      = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -Wshadow -Wno-unused-parameter -g
LDFLAGS  = -lreadline

SRCDIR = src
SRC    = $(wildcard $(SRCDIR)/*.cpp)
OBJ    = $(SRC:.cpp=.o)
TARGET = csh

# ---- Default target --------------------------------------------------------
.PHONY: all
all: $(TARGET)

$(TARGET): $(OBJ)
	$(CXX) $(OBJ) -o $@ $(LDFLAGS)

# ---- Debug build: AddressSanitizer + UBSan ---------------------------------
.PHONY: debug
debug: CXXFLAGS += -DDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer
debug: LDFLAGS  += -fsanitize=address,undefined
debug: $(TARGET)

# ---- Convenience targets ---------------------------------------------------
.PHONY: clean
clean:
	rm -f $(SRCDIR)/*.o $(SRCDIR)/*.d $(TARGET)

.PHONY: test
test: $(TARGET)
	bash tests/run_tests.sh

.PHONY: valgrind
valgrind: $(TARGET)
	valgrind --leak-check=full --track-fds=yes --error-exitcode=1 ./$(TARGET)

# ---- Dependency tracking (auto-generated .d files) -------------------------
DEPS = $(OBJ:.o=.d)
-include $(DEPS)

$(SRCDIR)/%.o: $(SRCDIR)/%.cpp
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
