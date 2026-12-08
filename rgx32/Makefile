CC      = wcc386
LINK    = wlink
CFLAGS  = -bt=dos -3s -os -wx -zq
CWSTUB  := $(shell dirname $$(dirname $$(which $(LINK))))/binw/cwstub.exe

TARGET_JSON = i586-unknown-dos.json
RUST_LIB    = target/i586-unknown-dos/release/librgx32.a

.PHONY: all clean

all: RGX32.EXE

$(RUST_LIB): Cargo.toml $(TARGET_JSON) src/lib.rs src/dos.rs src/search.rs $(wildcard src/adapters/*.rs) src/tv.rs src/walk.rs
	cargo +nightly build --release \
		-Z build-std=core,alloc,compiler_builtins \
		-Z build-std-features=compiler-builtins-mem \
		-Z json-target-spec \
		--target $(TARGET_JSON)

rgx32_rs.o: $(RUST_LIB) fix_relocs.py
	ld -m elf_i386 -r -u rgx32_main $(RUST_LIB) -o rgx32_rs.o
	python3 fix_relocs.py rgx32_rs.o

dos_shim.obj: c/dos_shim.c
	$(CC) $(CFLAGS) -fo=dos_shim.obj c/dos_shim.c

RGX32.EXE: dos_shim.obj rgx32_rs.o
	$(LINK) system causeway option quiet "option stub=$(CWSTUB)" option stack=256k name RGX32.EXE file dos_shim.obj,rgx32_rs.o

clean:
	rm -f dos_shim.obj rgx32_rs.o RGX32.EXE *.err *.map
	rm -rf target
