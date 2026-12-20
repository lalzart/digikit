/* Existing CPU status protocol; no preparation/cache or DSP algorithm changes. */
void lab_capi_status(void) {
 unsigned *counter=(unsigned *)0x9d14ffc8u;
 unsigned track=(*counter)++ & 15u, cap=0, stock=0, state=0;
 if((*(volatile unsigned *)(0x255970u+track*2u)&65535u)==2u) {
  unsigned raw=*(volatile unsigned *)(0x2559bau+track*0x60u)&65535u;
  unsigned on=raw>=128u && raw<=256u;
  for(unsigned lane=track*2u;lane<track*2u+2u;lane++) {
   if(*(volatile unsigned char *)(0x2412ccu+lane*0x1d8u+0x1b8u)) {
    if(on) cap=1; else stock=1;
   }
  }
  state=cap && stock ? 5u : cap ? 3u : stock ? 4u : 2u;
 }
 unsigned page=*(volatile unsigned *)0x261ca4u&1u;
 *(volatile unsigned short *)(0x26623au+(page<<12))=(unsigned short)(0xd000u|(track<<8)|state);
}
