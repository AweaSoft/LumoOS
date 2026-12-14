#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../apps/libo.c"
static void check(const char *source, const char *expected) {
 size_t n=strlen(source); memcpy(html,source,n); parse_html((uint32_t)n); wrap_text();
 if (strcmp(text,expected)) { printf("got: %s\nexpected: %s\n",text,expected); abort(); }
 for (unsigned i=0;i<line_count;i++) assert(line_length[i]<=COLUMNS && line_start[i]+line_length[i]<=text_length);
}
int main(void) {
 check("<head><title>hide</title></head><p>Hello &amp; &lt;x&gt; &quot;quoted&quot; &#65; &#x42; &nbsp; &#160; &unknown;</p><script>if (a < b) bad();</script><div>world</div>", "Hello & <x> \"quoted\" A B &unknown;\n\nworld");
 check("<p title='a > b'>OK</p><!-- nope > nope --> <style>hide</style><br>end", "OK\n\nend");
 check("word longword the quick brown fox jumps over the lazy dog again and again", "word longword the quick brown fox jumps over the lazy dog again and again");
 assert(line_count==2); assert(line_length[0]==48); assert(!strncmp(text+line_start[1],"lazy",4));
 memset(html,'A',150); parse_html(150); wrap_text(); assert(line_count==3 && line_length[0]==52 && line_length[1]==52 && line_length[2]==46);
 for (unsigned i=0;i<2050;i++) memcpy(html+i*5,"a<br>",5);
 parse_html(2050*5); wrap_text(); assert(line_count==LINE_LIMIT && layout_truncated);
 memset(html,'A',PAGE_LIMIT); parse_html(PAGE_LIMIT); wrap_text();
 assert(text_length==PAGE_LIMIT && line_count==(PAGE_LIMIT+COLUMNS-1)/COLUMNS);
 check("<h1>Big</h1><p>A <strong>bold</strong> <a href='/next?a=1&amp;b=2'>link</a></p><h2>Next</h2>", "Big\n\nA bold link\n\nNext");
 assert((style_at(0)>>1)==1 && (style_at(7)&1U));
 assert(line_count>=5 && line_height(0)>18 && line_length[1]==0);
 assert(link_count==1 && !strcmp(links[0],"/next?a=1&b=2"));
 assert(link_at(link_start[0])==1 && !strncmp(text+link_start[0],"link",4));
 { char url[ADDRESS_LIMIT+1];
   assert(resolve_url("https://example.org/dir/page", "/asset.bmp",url,1) && !strcmp(url,"https://example.org/asset.bmp"));
   assert(resolve_url("https://example.org/dir/page", "x.bmp",url,1) && !strcmp(url,"https://example.org/dir/x.bmp"));
   assert(!resolve_url("https://example.org/", "http://evil.invalid/x.bmp",url,1));
   assert(!resolve_url("https://example.org/", "javascript:alert(1)",url,0));
 }
 {
  const char *source = "<h1>Привет, Ёж!</h1><p>Текст <strong>жирный</strong> <a href='/ru'>ссылка</a> &#1040;&#x451; 🌍</p>";
  const uint8_t expected[] = {0x8f,0xb0,0xa8,0xa2,0xa5,0xb2,0x2c,0x20,0xc0,0xa6,0x21,0x0a,0x0a,0x92,0xa5,0xaa,0xb1,0xb2,0x20,0xa6,0xa8,0xb0,0xad,0xbb,0xa9,0x20,0xb1,0xb1,0xbb,0xab,0xaa,0xa0,0x20,0x80,0xc1,0x20,0x3f,0};
  memcpy(html,source,strlen(source));parse_html((uint32_t)strlen(source));wrap_text();
  assert(!memcmp(text,expected,sizeof(expected)));
  assert(link_count==1 && !strcmp(links[0],"/ru"));
  assert(link_end[0]-link_start[0]==6 && link_at(link_start[0])==1);
  assert(style_at(link_start[0])==0 && (style_at(link_start[0]-2)&1U));
  { int32_t y=106; unsigned found=0;
    for(unsigned i=0;i<line_count;i++) {
      uint32_t start=line_start[i], len=line_length[i];
      if(start<=link_start[0] && link_start[0]<start+len) {
        int32_t x=23+(int32_t)(link_start[0]-start)*12;
        assert(clicked_link(x,y)==1);found=1;break;
      }
      y+=(int32_t)line_height(i);
    }
    assert(found);
  }
  for(unsigned i=0;i<66;i++){unsigned bits=0;for(unsigned j=0;j<7;j++)bits|=libo_cyrillic[i][j];assert(bits && bits<32);}
 }
 {
  const uint8_t malformed[] = {'A',0xc0,0xaf,'B',0xe2,0x82,'<','b','>',0xd0,0x96,'<','/','b','>',0xf0,0x9f,0x98,0x80,0};
  const uint8_t expected[] = {'A','?','?','B','?','?',0x86,'?',0};
  memcpy(html,malformed,sizeof(malformed));parse_html(sizeof(malformed)-1);wrap_text();assert(!memcmp(text,expected,sizeof(expected)));
 }
 {
  for(unsigned i=0;i<80;i++){html[2*i]=0xd0;html[2*i+1]=0x90;}
  parse_html(160);wrap_text();assert(text_length==80 && line_count==2 && line_length[0]==52 && line_length[1]==28);
 }
 srand(1);
 for (unsigned t=0;t<20000;t++) {
  unsigned n=(unsigned)rand()%512;
  for(unsigned i=0;i<n;i++) html[i]=(uint8_t)rand();
  parse_html(n); wrap_text();
  assert(text_length<=PAGE_LIMIT && line_count<=LINE_LIMIT);
  for(unsigned i=0;i<line_count;i++) assert(line_length[i]<=COLUMNS && line_start[i]+line_length[i]<=text_length);
 }
 puts("PASS UTF-8 Cyrillic/Yo, numeric entities, malformed UTF-8, style/link/wrap and 20000 fuzz cases");
}
