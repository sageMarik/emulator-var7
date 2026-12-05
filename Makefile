CXX := g++
CXXFLAGS := -std=c++17 -Wall -Wextra -MMD -MP -Iinclude

TARGET := appendix/emulator.exe
WEB_TARGET := appendix/emulator_web.exe
OBJDIR := appendix
SRCDIR := src

VPATH := $(SRCDIR)

CORE_SRC := $(wildcard $(SRCDIR)/*.cpp)
CORE_OBJ := $(addprefix $(OBJDIR)/, $(notdir $(CORE_SRC:.cpp=.o)))
CLI_OBJ := $(OBJDIR)/main.o
WEB_OBJ := $(OBJDIR)/web_main.o
DEPS := $(CORE_OBJ:.o=.d) $(CLI_OBJ:.o=.d) $(WEB_OBJ:.o=.d)

all: $(TARGET) $(WEB_TARGET)

$(OBJDIR):
	@if not exist $(OBJDIR) mkdir $(OBJDIR)

$(OBJDIR)/%.o: %.cpp | $(OBJDIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET): $(CORE_OBJ) $(CLI_OBJ)
	$(CXX) $^ -o $@

$(WEB_TARGET): $(CORE_OBJ) $(WEB_OBJ)
	$(CXX) $^ -lws2_32 -lshell32 -o $@

-include $(DEPS)

clean:
	if exist $(OBJDIR) rmdir /S /Q $(OBJDIR)

.PHONY: all clean
