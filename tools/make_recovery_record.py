import sys, struct, zlib
kernel = open(sys.argv[1],'rb').read()
out = sys.argv[2]
crc = zlib.crc32(kernel) & 0xFFFFFFFF
rec = bytearray(512)
rec[0:4] = b'NWR4'           # magic
rec[4:8] = struct.pack('<I', len(kernel))
rec[8:12] = struct.pack('<I', crc)
rec[12:16] = struct.pack('<I', 1000)  # backup LBA
rec[16:20] = struct.pack('<I', (len(kernel)+511)//512) # backup sectors
name = b'NWdisketteOS 1.9 recovery'
rec[20:20+len(name)] = name
open(out,'wb').write(rec)
print('recovery record:', 'size=',len(kernel),'crc=%08X'%crc)
