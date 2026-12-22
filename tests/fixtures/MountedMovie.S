# Original big-endian PPC64 program used only by the mounted movie regression.
# Entry at 0xb000. Data inputs come only from LV2 reads of the mounted file.
# This limited test player consumes AVC Annex B with an AUD per picture;
# it is neither a general-purpose demultiplexer nor a cellDmux implementation.
.set reader,0x7400
.set path,0x7500
.set fd,0x7140
.set bytes,0x7148
.set extent,0x7150
.set length,0x7160
.set filter,0x7170
.set typ,0x7180
.set chan,0x7181
.set pic_count,0x7190
.set descs,0x9000
.set main,0x1000
.set fail,0x5000
.set start_pamf,0x920
.set select_pamf,0x928
.set type_pamf,0x92c
.set get_filter,0x930
.set extents,0x934
.macro ok
  cmpwi 3,0
  bne bad
.endm
.macro sys num
  li 11,\num
  sc
  ok
.endm
# r17=current packet, r18=end of declared input, r19=end of selected packet.
.macro need n
  addi 6,17,\n
  cmplw 6,18
  bgt bad
.endm
.text
.globl movie_start
movie_start:
  li 3,0x12
  bla 0x560                   # cellSysmoduleLoadModule(PAMF)
  ok
  li 3,path
  li 4,0
  li 5,fd
  li 6,0
  sys 801
  lwz 3,fd(0)
  li 4,0
  li 5,2                     # SEEK_END: get file size from the device
  li 6,length
  sys 818
  lwz 3,length(0)
  cmpwi 3,0
  bne bad
  lwz 30,length+4(0)
  cmplwi 30,2048
  ble bad
  lis 4,8                    # bounded single-file fixture: at most 512 KiB
  cmplw 30,4
  bgt bad
  lwz 3,fd(0)
  li 4,0
  li 5,0
  li 6,bytes
  sys 818
  lis 31,4                   # file image, entirely in ELF zero-fill memory
  mr 28,30
  mr 29,31
read_more:
  lwz 3,fd(0)
  mr 4,29
  mr 5,28
  li 6,bytes
  sys 802
  lwz 6,bytes(0)
  cmpwi 6,0
  bne bad
  lwz 6,bytes+4(0)
  cmplwi 6,0
  beq bad
  cmplw 6,28
  bgt bad
  add 29,29,6
  subf 28,6,28
  cmpwi 28,0
  bne read_more
  lwz 3,fd(0)
  sys 804
  mr 3,31
  mr 4,30
  li 5,extent
  li 6,extent+8
  bla extents
  ok
  lwz 3,extent(0)
  lwz 4,extent+8(0)
  or. 3,3,4
  bne bad
  lwz 3,extent+4(0)
  lwz 4,extent+12(0)
  cmplw 3,30
  bgt bad
  subf 5,3,30
  cmplw 5,4
  bne bad
  add 17,31,3
  add 18,31,30
  li 3,reader
  mr 4,31
  mr 5,30
  li 6,2                     # normal minimal-header query
  bla start_pamf
  ok
  li 3,reader
  bla 0x924                  # GetNumberOfStreams
  cmpwi 3,2
  bne bad
  li 20,0
find_video:
  li 3,reader
  mr 4,20
  bla select_pamf
  ok
  li 3,reader
  li 4,typ
  li 5,chan
  bla type_pamf
  ok
  lbz 3,typ(0)
  cmpwi 3,0                  # AVC, not the first stream by assumption
  beq selected
  addi 20,20,1
  cmpwi 20,2
  blt find_video
  b bad
selected:
  li 3,reader
  li 4,filter
  bla get_filter
  ok
  lwz 20,filter(0)            # exact major stream ID for that selection
  lis 21,16                  # next output byte: start of ES, 0x100000
packet:
  cmplw 17,18
  beq split
  need 4
  lbz 3,0(17)
  lbz 4,1(17)
  or. 3,3,4
  bne bad
  lbz 3,2(17)
  cmpwi 3,1
  bne bad
  lbz 7,3(17)
  cmpwi 7,0xba
  beq pack
  cmpwi 7,0xb9
  beq endcode
  need 6
  lbz 3,4(17)
  lbz 4,5(17)
  slwi 3,3,8
  add 3,3,4
  addi 19,17,6
  add 19,19,3
  cmplw 19,18
  bgt bad
  cmpwi 7,0xbb
  beq next_packet
  cmpwi 7,0xbe
  beq next_packet
  cmpwi 7,0xbf
  beq next_packet
  cmpwi 7,0xbd
  beq pes
  cmplwi 7,0xc0
  blt bad
  cmplwi 7,0xef
  bgt bad
pes:
  addi 6,17,9
  cmplw 6,19
  bgt bad
  lbz 3,6(17)
  andi. 3,3,0xf0             # MPEG-2 PES only; reject scrambled data
  cmpwi 3,0x80
  bne bad
  lbz 3,8(17)
  add 6,6,3
  cmplw 6,19
  bgt bad
  cmplw 7,20
  bne next_packet
  # Source and dest cannot overlap: all selected bytes <= bounded file size.
copy:
  cmplw 6,19
  beq next_packet
  lbz 3,0(6)
  stb 3,0(21)
  addi 6,6,1
  addi 21,21,1
  b copy
next_packet:
  mr 17,19
  b packet
pack:
  need 14
  lbz 3,4(17)
  andi. 3,3,0xc0
  cmpwi 3,0x40
  bne bad
  lbz 3,13(17)
  andi. 3,3,7
  addi 17,17,14
  add 17,17,3
  cmplw 17,18
  bgt bad
  b packet
endcode:
  # Declared PAMF payload may include sector padding after the program end.
split:
  lis 17,16                  # contiguous AVC ES; detect AUDs across PES cuts
  li 20,0                    # no AU until the first AUD
  li 22,0                    # number of completed descriptors
  lis 23,0
  ori 23,23,descs
scan:
  addi 3,17,4
  cmplw 3,21
  bgt last
  lbz 3,0(17)
  lbz 4,1(17)
  or. 3,3,4
  bne advance
  lbz 3,2(17)
  cmpwi 3,1
  bne advance
  lbz 3,3(17)
  cmpwi 3,9                  # AUD NAL has nal_ref_idc zero
  bne advance
  mr 24,17
  lis 6,16
  cmplw 24,6
  beq boundary
  lbz 3,-1(24)
  cmpwi 3,0
  bne boundary
  addi 24,24,-1              # include the Annex B zero_byte when present
boundary:
  cmpwi 20,0
  bne store_au
  cmplw 24,6                 # this fixture requires a leading AUD
  bne bad
  mr 20,24
  b advance
store_au:
  bl save
  mr 20,24
advance:
  addi 17,17,1
  b scan
last:
  cmpwi 20,0
  beq bad
  mr 24,21
  bl save
  stw 22,pic_count(0)
  ba main
save:
  cmplwi 22,64               # descriptor arena for up to 64 pictures
  bge bad
  subf 3,20,24
  cmpwi 3,0
  ble bad
  stw 20,0(23)
  stw 3,4(23)
  li 3,-1                    # documented no-timestamp sentinel
  stw 3,8(23)
  stw 3,12(23)
  stw 3,16(23)
  stw 3,20(23)
  addi 23,23,40
  addi 22,22,1
  blr
bad:
  ba fail
