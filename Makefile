CXX      = g++
CXXFLAGS = -O3 -std=c++11 -Wall -Wextra -pthread

# Builds vector, matrix, and test.cpp (if present)
SRCS     = vector.cpp matrix.cpp $(wildcard test.cpp)
EXE      = $(SRCS:.cpp=)

.PHONY: all run clean

all: $(EXE)

# $< compiles only the .cpp file while still tracking changes to the header
%: %.cpp simple-multithreader.h
	$(CXX) $(CXXFLAGS) $< -o $@

run: all
	./vector
	./matrix
	@if [ -f ./test ]; then ./test; fi

clean:
	rm -f vector matrix test *.gch