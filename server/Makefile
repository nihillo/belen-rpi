CXX      := g++
CXXFLAGS := -std=c++20 -O2 -Wall -Wextra -pthread
TARGET   := server
SRCS     := server.cpp

.PHONY: all mock clean

# Compilación para Raspberry Pi (requiere liblgpio-dev instalado)
all: $(SRCS) belen_lights.hpp
	$(CXX) $(CXXFLAGS) $(SRCS) -o $(TARGET) -llgpio

# Compilación en modo simulación para PC (sin hardware GPIO)
mock: $(SRCS) belen_lights.hpp
	$(CXX) $(CXXFLAGS) -DMOCK_GPIO $(SRCS) -o $(TARGET)

clean:
	rm -f $(TARGET)
