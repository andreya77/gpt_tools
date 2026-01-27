.PHONY: all clean

all: gt

clean:
	rm   -f gt gt.o

%: %.cpp
#	@echo "Using %: %.cpp"
	g++ $(CFLAGS) $(CPPFLAGS) $< -o $@

#gt: gt.cpp
#	g++ $< -o $@
