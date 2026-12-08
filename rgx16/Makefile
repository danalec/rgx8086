CC      = wcc
LINK    = wlink
CFLAGS  = -bt=dos -ml -0 -os -wx -zq

CORE_OBJS = regex.obj stream.obj walk.obj adp_com.obj
CORE_LINK = regex.obj,stream.obj,walk.obj,adp_com.obj

EXES = RGX16.EXE RGX16MIN.EXE RGX16DOC.EXE RGX16TAB.EXE RGX16ARC.EXE RGX16BBS.EXE RGX16SYS.EXE

all: $(EXES)

RGX16.EXE: main_cls.obj $(CORE_OBJS) tv.obj tinf.obj adp_zip.obj adp_doc_cls.obj adp_tab_cls.obj adp_cls.obj
	$(LINK) system dos option quiet option stack=16k name RGX16.EXE file main_cls.obj,$(CORE_LINK),tv.obj,tinf.obj,adp_zip.obj,adp_doc_cls.obj,adp_tab_cls.obj,adp_cls.obj

RGX16MIN.EXE: main_min.obj $(CORE_OBJS) adp_min.obj
	$(LINK) system dos option quiet option stack=16k name RGX16MIN.EXE file main_min.obj,$(CORE_LINK),adp_min.obj

RGX16DOC.EXE: main_doc.obj $(CORE_OBJS) adp_doc_full.obj adp_doc.obj
	$(LINK) system dos option quiet option stack=16k name RGX16DOC.EXE file main_doc.obj,$(CORE_LINK),adp_doc_full.obj,adp_doc.obj

RGX16TAB.EXE: main_tab.obj $(CORE_OBJS) adp_tab_full.obj adp_tab.obj
	$(LINK) system dos option quiet option stack=16k name RGX16TAB.EXE file main_tab.obj,$(CORE_LINK),adp_tab_full.obj,adp_tab.obj

RGX16ARC.EXE: main_arc.obj $(CORE_OBJS) tinf.obj adp_zip.obj adp_arc_m.obj adp_arc.obj
	$(LINK) system dos option quiet option stack=16k name RGX16ARC.EXE file main_arc.obj,$(CORE_LINK),tinf.obj,adp_zip.obj,adp_arc_m.obj,adp_arc.obj

RGX16BBS.EXE: main_bbs.obj $(CORE_OBJS) tinf.obj adp_zip.obj adp_ansi.obj adp_bbs_m.obj adp_bbs.obj
	$(LINK) system dos option quiet option stack=16k name RGX16BBS.EXE file main_bbs.obj,$(CORE_LINK),tinf.obj,adp_zip.obj,adp_ansi.obj,adp_bbs_m.obj,adp_bbs.obj

RGX16SYS.EXE: main_sys.obj $(CORE_OBJS) adp_sys_m.obj adp_sys.obj
	$(LINK) system dos option quiet option stack=16k name RGX16SYS.EXE file main_sys.obj,$(CORE_LINK),adp_sys_m.obj,adp_sys.obj

# --- Shared core objects ---
regex.obj: src/regex.c src/regex.h src/rgx16.h
	$(CC) $(CFLAGS) -fo=regex.obj src/regex.c

stream.obj: src/stream.c src/stream.h src/regex.h src/rgx16.h
	$(CC) $(CFLAGS) -fo=stream.obj src/stream.c

walk.obj: src/walk.c src/walk.h src/adapters.h src/regex.h src/rgx16.h
	$(CC) $(CFLAGS) -fo=walk.obj src/walk.c

tinf.obj: src/tinf.c src/tinf.h src/rgx16.h
	$(CC) $(CFLAGS) -fo=tinf.obj src/tinf.c

tv.obj: src/tv.c src/tv.h src/stream.h src/regex.h src/walk.h src/rgx16.h
	$(CC) $(CFLAGS) -fo=tv.obj src/tv.c

adp_com.obj: src/adp_com.c src/adp_com.h src/stream.h src/regex.h src/rgx16.h
	$(CC) $(CFLAGS) -fo=adp_com.obj src/adp_com.c

adp_zip.obj: src/adp_zip.c src/adp_zip.h src/adp_com.h src/tinf.h
	$(CC) $(CFLAGS) -fo=adp_zip.obj src/adp_zip.c

adp_doc_cls.obj: src/adp_doc.c src/adp_doc.h src/adp_com.h
	$(CC) $(CFLAGS) -DRGX_CLASSIC_SUBSET -fo=adp_doc_cls.obj src/adp_doc.c

adp_doc_full.obj: src/adp_doc.c src/adp_doc.h src/adp_com.h
	$(CC) $(CFLAGS) -fo=adp_doc_full.obj src/adp_doc.c

adp_ansi.obj: src/adp_doc.c src/adp_doc.h src/adp_com.h
	$(CC) $(CFLAGS) -DRGX_ANSI_ONLY -fo=adp_ansi.obj src/adp_doc.c

adp_tab_cls.obj: src/adp_tab.c src/adp_tab.h src/adp_com.h
	$(CC) $(CFLAGS) -DRGX_CLASSIC_SUBSET -fo=adp_tab_cls.obj src/adp_tab.c

adp_tab_full.obj: src/adp_tab.c src/adp_tab.h src/adp_com.h
	$(CC) $(CFLAGS) -fo=adp_tab_full.obj src/adp_tab.c

adp_arc_m.obj: src/adp_arc.c src/adp_arc.h src/adp_com.h src/tinf.h
	$(CC) $(CFLAGS) -fo=adp_arc_m.obj src/adp_arc.c

adp_bbs_m.obj: src/adp_bbs.c src/adp_bbs.h src/adp_zip.h src/adp_com.h src/tinf.h
	$(CC) $(CFLAGS) -fo=adp_bbs_m.obj src/adp_bbs.c

adp_sys_m.obj: src/adp_sys.c src/adp_sys.h src/adp_com.h
	$(CC) $(CFLAGS) -fo=adp_sys_m.obj src/adp_sys.c

# --- Per-flavor main + dispatcher ---
main_cls.obj: src/main.c src/rgx16.h src/regex.h src/tv.h src/walk.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_CLASSIC -DRGX_FEAT_TV -fo=main_cls.obj src/main.c

main_min.obj: src/main.c src/rgx16.h src/regex.h src/walk.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_MIN -fo=main_min.obj src/main.c

main_doc.obj: src/main.c src/rgx16.h src/regex.h src/walk.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_DOC -fo=main_doc.obj src/main.c

main_tab.obj: src/main.c src/rgx16.h src/regex.h src/walk.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_TAB -fo=main_tab.obj src/main.c

main_arc.obj: src/main.c src/rgx16.h src/regex.h src/walk.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_ARC -fo=main_arc.obj src/main.c

main_bbs.obj: src/main.c src/rgx16.h src/regex.h src/walk.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_BBS -fo=main_bbs.obj src/main.c

main_sys.obj: src/main.c src/rgx16.h src/regex.h src/walk.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_SYS -fo=main_sys.obj src/main.c

adp_cls.obj: src/adapters.c src/adapters.h src/adp_com.h src/adp_zip.h src/adp_doc.h src/adp_tab.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_CLASSIC -fo=adp_cls.obj src/adapters.c

adp_min.obj: src/adapters.c src/adapters.h src/adp_com.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_MIN -fo=adp_min.obj src/adapters.c

adp_doc.obj: src/adapters.c src/adapters.h src/adp_com.h src/adp_doc.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_DOC -fo=adp_doc.obj src/adapters.c

adp_tab.obj: src/adapters.c src/adapters.h src/adp_com.h src/adp_tab.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_TAB -fo=adp_tab.obj src/adapters.c

adp_arc.obj: src/adapters.c src/adapters.h src/adp_com.h src/adp_zip.h src/adp_arc.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_ARC -fo=adp_arc.obj src/adapters.c

adp_bbs.obj: src/adapters.c src/adapters.h src/adp_com.h src/adp_zip.h src/adp_doc.h src/adp_bbs.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_BBS -fo=adp_bbs.obj src/adapters.c

adp_sys.obj: src/adapters.c src/adapters.h src/adp_com.h src/adp_sys.h
	$(CC) $(CFLAGS) -DRGX_FLAVOR_SYS -fo=adp_sys.obj src/adapters.c

clean:
	rm -f *.obj *.err *.map *.EXE
