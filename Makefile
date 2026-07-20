CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11

ifeq ($(OS),Windows_NT)
EXEEXT := .exe
LDLIBS := -lws2_32
else
EXEEXT :=
LDLIBS :=
endif

all: sender$(EXEEXT) receiver$(EXEEXT)

sender$(EXEEXT): sender.c
	$(CC) $(CFLAGS) -o $@ sender.c $(LDLIBS)

receiver$(EXEEXT): receiver.c
	$(CC) $(CFLAGS) -o $@ receiver.c $(LDLIBS)

clean:
	rm -f sender receiver sender.exe receiver.exe
