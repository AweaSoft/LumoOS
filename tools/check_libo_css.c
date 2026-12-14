#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../apps/libo.c"
static uint8_t scratch[65536];
static int requests, fake_redirect;
static uint8_t *scratch_api(uint32_t *x){(void)x;return scratch;}
static int32_t get_api(const char *url,struct NetHttpResult *r,uint8_t *out,uint32_t capacity){
 const char *sheet=".external { color: #aabbcc; font-weight: 700 }";size_t n=strlen(sheet);assert(!strcmp(url,"http://example.test/assets/main.css"));assert(capacity>=n);requests++;memcpy(out,sheet,n);memset(r,0,sizeof(*r));strcpy(r->status,fake_redirect?"HTTP/1.1 302 Found":"HTTP/1.1 200 OK");r->body_length=r->body_total=n;return NET_OK;
}
static void parse(const char *s){size_t n=strlen(s);assert(n<=PAGE_LIMIT);memcpy(html,s,n);parse_html((uint32_t)n);wrap_text();}
static struct CssValue value(const char *word){char *p=strstr(text,word);assert(p);return css_palette[html[PAGE_LIMIT+(p-text)]];}
int main(void){
 struct CssValue v;struct LxeApi f={0};
 api=0;download_api_available=0;
 parse("<html><head><style>body { background: #123; color: navy } p { color: red; font-weight:bold } .x { color:#09a } #special {color:blue} @media screen { p { color:yellow } } </style></head><body><p class='x' id='special'>Blue <span style='color:#ff0088; background-color: yellow; font-weight: normal'>Pink</span> Again</p><p>Red</p></body></html>");
 assert(css_page_background==0x112233);
 v=value("Blue");assert(v.fg==0x0000ff&&v.bg==0x112233&&v.bold==2);
 v=value("Pink");assert(v.fg==0xff0088&&v.bg==0xffff00&&v.bold==1);
 v=value("Again");assert(v.fg==0x0000ff&&v.bg==0x112233&&v.bold==2);
 v=value("Red");assert(v.fg==0xff0000&&v.bold==2);
 assert((style_at((uint32_t)(strstr(text,"Blue")-text))&1U)==1);
 assert((style_at((uint32_t)(strstr(text,"Pink")-text))&1U)==0);
 parse("<p>Default <b>bold</b> <a href='/x'>link</a></p>");v=value("Default");assert(!v.has_fg&&v.bg==WHITE);assert(css_page_background==WHITE);assert(link_count==1);
 parse("<style>.MiX {color:#abc} .mix {color:red}</style><p class='MiX'>Caps</p>");v=value("Caps");assert(v.fg==0xaabbcc);
 f.http_scratch=scratch_api;f.http_get=get_api;api=&f;download_api_available=1;copy_text(address,sizeof(address),"http://example.test/index.html");requests=0;
 parse("<head><link rel='stylesheet' href='/assets/main.css'><link rel='stylesheet' href='http://evil.test/x.css'></head><p class='external'>Remote</p>");
 assert(requests==1);v=value("Remote");assert(v.fg==0xaabbcc&&v.bold==2);
 copy_text(address,sizeof(address),"example.test/index.html");requests=0;
 parse("<link rel='preload STYLESHEET' href='/assets/main.css'><p class='external'>Remote</p>");assert(requests==1);v=value("Remote");assert(v.fg==0xaabbcc);
 copy_text(address,sizeof(address),"http://example.test/index.html");
 fake_redirect=1;requests=0;parse("<link rel='stylesheet' href='/assets/main.css'><p class='external'>Remote</p>");assert(requests==1);v=value("Remote");assert(!v.has_fg);fake_redirect=0;
 api=0;download_api_available=0;srand(897);
 for(unsigned t=0;t<20000;t++) {
  uint8_t malformed[512];unsigned n=(unsigned)rand()%sizeof(malformed);
  for(unsigned i=0;i<n;i++) malformed[i]=(uint8_t)rand();
  css_rule_count=0;css_sheet(malformed,n);assert(css_rule_count<=CSS_RULE_LIMIT);
  css_declarations(malformed,n,&(struct CssRule){0});
 }
 { char deep[8192];unsigned p=0;
   for(unsigned i=0;i<100;i++) p+=(unsigned)sprintf(deep+p,"<span style='color:red'>");
   p+=(unsigned)sprintf(deep+p,"deep");for(unsigned i=0;i<100;i++)p+=(unsigned)sprintf(deep+p,"</span>");
   parse(deep);assert(strstr(text,"deep"));assert(css_depth<=CSS_DEPTH_LIMIT);
 }
 for(unsigned t=0;t<25000;t++){unsigned n=(unsigned)rand()%700;for(unsigned i=0;i<n;i++)html[i]=(uint8_t)rand();parse_html(n);wrap_text();assert(text_length<=PAGE_LIMIT && css_palette_count<=CSS_PALETTE_LIMIT && css_rule_count<=CSS_RULE_LIMIT);}
 puts("PASS CSS inline/style/external, specificity, inheritance, reset, same-origin, redirect rejection 25000 random malformed pages and 20000 malformed stylesheets");
}
