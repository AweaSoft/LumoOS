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
 check("<head><title>hide</title></head><p>Hello &amp; &lt;x&gt; &quot;quoted&quot; &#65; &#x42; &nbsp; &#160; &unknown;</p><script>if (a < b) bad();</script><div>world</div>", "Hello & <x> \"quoted\" A B &unknown;\nworld");
 check("<p title='a > b'>OK</p><!-- nope > nope --> <style>hide</style><br>end", "OK\nend");
 check("word longword the quick brown fox jumps over the lazy dog again and again", "word longword the quick brown fox jumps over the lazy dog again and again");
 assert(line_count==2); assert(line_length[0]==48); assert(!strncmp(text+line_start[1],"lazy",4));
 memset(html,'A',150); parse_html(150); wrap_text(); assert(line_count==3 && line_length[0]==52 && line_length[1]==52 && line_length[2]==46);
 for (unsigned i=0;i<2050;i++) memcpy(html+i*5,"a<br>",5);
 parse_html(2050*5); wrap_text(); assert(line_count==LINE_LIMIT && layout_truncated);
 memset(html,'A',PAGE_LIMIT); parse_html(PAGE_LIMIT); wrap_text();
 assert(text_length==PAGE_LIMIT && line_count==(PAGE_LIMIT+COLUMNS-1)/COLUMNS);
 srand(1);
 for (unsigned t=0;t<20000;t++) {
  unsigned n=(unsigned)rand()%512;
  for(unsigned i=0;i<n;i++) html[i]=(uint8_t)rand();
  parse_html(n); wrap_text();
  assert(text_length<=PAGE_LIMIT && line_count<=LINE_LIMIT);
  for(unsigned i=0;i<line_count;i++) assert(line_length[i]<=COLUMNS && line_start[i]+line_length[i]<=text_length);
 }
 puts("PASS HTML entities, tags, comments, CSS/JS, word wrapping, 20000 fuzz cases");
}
