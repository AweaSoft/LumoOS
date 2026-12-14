#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
extern int image_decode(const uint8_t *,uint32_t,uint8_t *,uint32_t,uint32_t *,uint32_t *);
static uint32_t state=42;
static uint32_t rnd(void){state^=state<<13;state^=state>>17;state^=state<<5;return state;}
int main(void){
 const char *paths[]={"tools/fixtures/images/alpha.png","tools/fixtures/images/baseline.jpg","tools/fixtures/images/progressive.jpg","tools/fixtures/images/lossy.webp","tools/fixtures/images/lossless.webp","tools/fixtures/images/image.bmp"};
 uint8_t *in=malloc(1048576),*temp=malloc(1048576),*out=malloc(1024*1024*4);uint32_t w,h;assert(in&&temp&&out);
 for(unsigned i=0;i<6;i++){
  FILE *f=fopen(paths[i],"rb");assert(f);size_t n=fread(in,1,1048576,f);fclose(f);assert(image_decode(in,n,out,1024*1024*4,&w,&h)==0&&w==123&&h==97);
  for(size_t k=0;k<n;k+=n/80+1)(void)image_decode(in,k,out,1024*1024*4,&w,&h);
  for(unsigned t=0;t<1000;t++){memcpy(temp,in,n);for(unsigned j=0;j<3;j++)temp[rnd()%n]^=(uint8_t)(1U<<(rnd()%8));(void)image_decode(temp,n,out,1024*1024*4,&w,&h);}
 }
 free(in);free(temp);free(out);puts("PASS image codecs: six formats, truncated input and 6000 mutations");
}
