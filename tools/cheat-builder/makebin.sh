#!/bin/bash
docker run --rm -v /root/3ds/devkit/gbatool/devkitadv:/var/devkit -v /root/3ds/devkit/gbatool/asm:/var/asm i386/debian:buster-slim bash /var/asm/build.sh
