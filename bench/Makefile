CC     = wcc
LINK   = wlink
CFLAGS = -bt=dos -ml -0 -os -wx -zq

all: TIMER.EXE

TIMER.EXE: timer.obj
	$(LINK) system dos option quiet option stack=8k name TIMER.EXE file timer.obj

timer.obj: timer.c
	$(CC) $(CFLAGS) -fo=timer.obj timer.c

clean:
	rm -f timer.obj TIMER.EXE *.err *.map
