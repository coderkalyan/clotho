# Same recipe as rocket-chip/bootrom/Makefile, but with a riscv32-unknown-elf
# toolchain on PATH (it assembles rv64 fine).
PFX = riscv32-unknown-elf-
ARCH = -march=rv64imac_zicsr -mabi=lp64
bootrom_img = bootrom.img

all: $(bootrom_img)

%.img: %.bin
	dd if=$< of=$@ bs=128 count=1

%.bin: %.elf
	$(PFX)objcopy -O binary $< $@

%.elf: %.S linker.ld
	$(PFX)gcc $(ARCH) -Tlinker.ld $< -nostdlib -static -Wl,--no-gc-sections -o $@
