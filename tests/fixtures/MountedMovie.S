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
.set pcm_blocks,0x7600
.set flt_scale,0x7604
.set flt_tmp,0x7608
.set param,0x7610
.set port,0x7630
.set config,0x7640
.set queue,0x7660
.set key,0x7668
.set event,0x7670
.set started,0x7690
.set assigned,0x7694
.set consumed,0x7698
.set lastidx,0x769c
.set target,0x76a0
.set pictures,0x7074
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
  b .Lstart
  b sound_picture
  b sound_end
.Lstart:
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
  li 15,-1                   # video index and LPCM PES/substream not known yet
  li 14,-1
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
  bne try_audio
  mr 15,20
  b next_track
try_audio:
  cmpwi 3,3
  bne bad
  li 3,reader
  li 4,filter
  bla get_filter
  ok
  lwz 14,filter+4(0)
  lwz 3,filter(0)
  cmpwi 3,0xbd
  bne bad
next_track:
  addi 20,20,1
  cmpwi 20,2
  blt find_video
  cmpwi 15,-1
  beq bad
  cmpwi 14,-1
  beq bad
  li 3,reader
  mr 4,15
  bla select_pamf
  ok
  li 3,reader
  li 4,filter
  bla get_filter
  ok
  lwz 20,filter(0)            # exact major stream ID for that selection
  lis 26,24                  # raw audio region starts at 0x180000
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
  beq copy
  cmpwi 7,0xbd
  bne next_packet
  addi 3,6,4
  cmplw 3,19
  bgt bad
  lbz 4,0(6)
  cmplw 4,14
  bne next_packet
  lbz 4,1(6)
  cmpwi 4,0x31
  bne bad
  lbz 4,2(6)
  andi. 4,4,0xc0
  cmpwi 4,0x40
  bne bad
  mr 6,3
pcm_copy:
  cmplw 6,19
  beq next_packet
  lbz 3,0(6)
  stb 3,0(26)
  addi 6,6,1
  addi 26,26,1
  b pcm_copy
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
  # Convert signed 16-bit BE samples to normalized BE floats before starting
  # the audio clock. Here we require complete 256-frame stereo blocks.
  lis 17,24
  subf 3,17,26
  andi. 4,3,1023
  bne bad
  srwi 4,3,10
  cmplwi 4,32                # fixture includes at least one full 32-slot ring
  blt bad
  stw 4,pcm_blocks(0)
  # This limited reference player knows its generated clip is constant 25 Hz.
  # Make sure the two tracks span the same interval: N * 48000 = frames * 25.
  mulli 4,4,6400             # 256 * 25
  mulli 5,22,48000/2         # avoid signed-16 immediate overflow
  add 5,5,5
  cmplw 4,5
  bne bad
  lis 18,48                  # contiguous preconverted blocks at 0x300000
  lis 3,0x3800               # 1/32768, IEEE float32
  stw 3,flt_scale(0)
  lfs 1,flt_scale(0)
convert:
  lha 3,0(17)
  std 3,flt_tmp(0)
  lfd 0,flt_tmp(0)
  fcfid 0,0
  fmuls 0,0,1
  stfs 0,0(18)
  addi 17,17,2
  addi 18,18,4
  cmplw 17,26
  blt convert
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

# Real guest cellAudio imports. Only the guest populates the ring. PICOUT
# waits for the block enclosing the picture's presentation time (25 Hz).
.macro audio n
  bla 0xa80 + 4*\n
  ok
.endm
sound_picture:
  mflr 29
  lwz 3,started(0)
  cmpwi 3,0
  bne audio_ready
  li 3,0x11
  bla 0x560
  ok
  audio 0
  li 3,2
  stw 3,param+4(0)
  li 3,32
  stw 3,param+12(0)
  li 3,param
  li 4,port
  audio 1
  lwz 3,port(0)
  li 4,config
  audio 2
  li 3,queue
  li 4,key
  audio 3
  ld 3,key(0)
  audio 4
prefill:
  bl fill_next
  lwz 3,assigned(0)
  cmpwi 3,32
  blt prefill
  lwz 3,port(0)
  audio 5
  li 3,1
  stw 3,started(0)
audio_ready:
  lwz 3,pictures(0)
  mulli 3,3,15
  addi 3,3,1
  srwi 3,3,1                 # ceil(picture index * 48000/(25*256))
  stw 3,target(0)
  bl wait_blocks
  mtlr 29
  blr
sound_end:
  mflr 29
  lwz 3,started(0)
  cmpwi 3,1
  bne bad
  lwz 3,pcm_blocks(0)
  stw 3,target(0)
  bl wait_blocks
  lwz 3,port(0)
  audio 6                    # Stop
  ld 3,key(0)
  audio 7                    # detach notify queue
  lwz 3,queue(0)
  li 4,0
  sys 129
  lwz 3,port(0)
  audio 8                    # Close
  audio 9                    # Quit
  li 3,0x11
  bla 0x564                  # unload module
  ok
  mtlr 29
  blr
wait_blocks:
  mflr 28
wait_cursor:
  lwz 3,consumed(0)
  lwz 4,target(0)
  cmplw 3,4
  bge cursor_ready
  lwz 3,queue(0)
  li 4,event
  lis 5,3
  ori 5,5,0xd090              # 250000 us; bounded wait
  sys 130
  # Read the ring index: notifications may coalesce; never assume one block.
  lwz 3,config(0)
  lwz 4,4(3)
  lwz 5,lastidx(0)
  subf 5,5,4
  andi. 5,5,31
  stw 4,lastidx(0)
  lwz 3,consumed(0)
  add 3,3,5
  stw 3,consumed(0)
  addi 27,3,32               # refill all slots known free as of this event
refill:
  lwz 3,assigned(0)
  cmplw 3,27
  bge wait_cursor
  lwz 4,pcm_blocks(0)
  cmplw 3,4
  bge wait_cursor
  bl fill_next
  b refill
cursor_ready:
  mtlr 28
  blr
fill_next:
  lwz 5,assigned(0)
  slwi 6,5,11
  lis 7,48
  add 6,6,7
  andi. 7,5,31
  slwi 7,7,11
  lwz 8,config+28(0)
  add 7,7,8
  li 8,64
  mtctr 8
copy_block:
  ld 3,0(6)
  std 3,0(7)
  ld 3,8(6)
  std 3,8(7)
  ld 3,16(6)
  std 3,16(7)
  ld 3,24(6)
  std 3,24(7)
  addi 6,6,32
  addi 7,7,32
  bdnz copy_block
  addi 5,5,1
  stw 5,assigned(0)
  blr
