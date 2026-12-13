#!/bin/bash
# Makes the files we share in the demo. They are filled with random bytes, so nothing can
# compress them and every byte of a download can be checked with sha256sum.
#   file1.bin, file2.bin : 3 MB each  (the 2 files the project statement asks for, >= 2 MB)
#   big.bin              : 10 MB      (used for the graphs)
cd "$(dirname "$0")/../.." || exit 1
mkdir -p shared_files
[ -f shared_files/file1.bin ] || head -c 3145728  /dev/urandom > shared_files/file1.bin
[ -f shared_files/file2.bin ] || head -c 3145728  /dev/urandom > shared_files/file2.bin
[ -f shared_files/big.bin ]   || head -c 10485760 /dev/urandom > shared_files/big.bin
ls -l shared_files
sha256sum shared_files/*
