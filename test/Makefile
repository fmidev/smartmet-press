# Unit tests of the qdpress -J converter. Run with "make test" here or in the parent directory.
# The tests link the press objects built by the parent Makefile (all but main).

PROG = $(patsubst %.cpp,%,$(wildcard *Test.cpp))

REQUIRES = jsoncpp

include $(or $(PREFIX),$(shell smartbuildcfg --prefix))/share/smartmet/devel/makefile.inc

DEFINES = -DUNIX

INCLUDES += \
	-I../include \
	-I$(includedir)/smartmet \
	-I$(includedir)/smartmet/newbase

PRESS_OBJS = $(filter-out ../obj/qdpress.o, $(wildcard ../obj/*.o))

LIBS += $(PREFIX_LDFLAGS) \
	$(REQUIRED_LIBS) \
	-lsmartmet-newbase \
	-lsmartmet-macgyver \
	-lboost_iostreams \
	-lstdc++ -lm

all: $(PROG)

clean:
	rm -f $(PROG) *~

test: $(PROG)
	@echo Running tests:
	@ok=true; \
	for prog in $(PROG); do \
	./$$prog || ok=false; \
	done; \
	$$ok

$(PROG) : % : %.cpp Makefile ../qdpress
	$(CXX) $(CFLAGS) $(DEFINES) -o $@ $@.cpp $(INCLUDES) $(PRESS_OBJS) $(LIBS)

../qdpress:
	$(MAKE) -C ..
