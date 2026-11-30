#!/bin/bash
PATH=$PATH:/var/devkit/bin
arm-agb-elf-objdump -D -m arm -b binary /var/asm/code.bin
