#
# Makefile for user-level threading library
#
# Author: Kuei Sun, Angela Demke Brown, Ashvin Goel
# E-mail: kuei.sun@mail.utoronto.ca
#
# University of Toronto, 2023
#

# debug or release
CONF := debug
CFLAGS := -Wall -Wextra -Werror -D_GNU_SOURCE -D_XOPEN_SOURCE=600

ifeq ($(CONF),debug)
CFLAGS   += -g -O0 -ggdb3
else ifeq ($(CONF),release)
CFLAGS   += -O3
else
$(error CONF must be either debug or release)
endif

TESTSRC := $(wildcard test/*.c)
SOURCES := $(wildcard *.c)
COMMON_OBJECTS := $(SOURCES:.c=.o)
TARGET := $(TESTSRC:.c=)
DEPEND := .depend

# Make sure that 'all' is the first target
all: $(DEPEND) $(TARGET)

clean:
	rm -rf *.stackdump *.o test/*.o test/*.exe *.d $(TARGET) $(DEPEND) *.exe

realclean: clean
	rm -rf *~ *.log *.out

$(DEPEND):
	$(CC) -MM -D_GNU_SOURCE -D_XOPEN_SOURCE=600 *.c > $(DEPEND)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET) : % : %.o test/test.h $(COMMON_OBJECTS)
	$(CC) $(CFLAGS) -o $@ $< $(COMMON_OBJECTS)

test/%.o: CFLAGS += -Wno-cast-function-type -Wno-deprecated-declarations

test/crash test/deadlock : % : %.o test/test.h test/timeout.h $(COMMON_OBJECTS)

ifeq ($(DEPEND),$(wildcard $(DEPEND)))
include $(DEPEND)
endif
