/* Deliberately small CSS subset. No scripts, imports, selectors with combinators,
   remote fonts, layout engines, or cross-origin stylesheet requests. */
#define CSS_RULE_LIMIT 48U
#define CSS_DEPTH_LIMIT 32U
#define CSS_PALETTE_LIMIT 64U
#define CSS_SHEET_LIMIT 8192U

struct CssValue { uint32_t fg, bg; uint8_t bold, has_fg; };
struct CssRule { char selector[32]; uint32_t fg, bg; uint8_t set, bold, specificity; };
struct CssFrame { uint32_t tag; struct CssValue value; };
static struct CssRule css_rules[CSS_RULE_LIMIT];
static struct CssFrame css_stack[CSS_DEPTH_LIMIT];
static struct CssValue css_palette[CSS_PALETTE_LIMIT], css_current;
static uint32_t css_rule_count, css_depth, css_overflow, css_palette_count;
static uint32_t css_page_background = WHITE;
static uint8_t css_current_index;

static uint8_t css_space(uint8_t c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
static int css_equal(const uint8_t *s, uint32_t n, const char *word)
{
    uint32_t i = 0; while (i < n && word[i] && lower((char)s[i]) == word[i]) i++;
    return i == n && word[i] == 0;
}
static uint32_t css_hash(const uint8_t *s, uint32_t n)
{
    uint32_t hash = 2166136261U;
    for (uint32_t i = 0; i < n; i++) hash = (hash ^ (uint8_t)lower((char)s[i])) * 16777619U;
    return hash;
}
static uint8_t css_hex(uint8_t c)
{
    c = (uint8_t)lower((char)c);
    if (c >= '0' && c <= '9') return (uint8_t)(c - '0');
    if (c >= 'a' && c <= 'f') return (uint8_t)(c - 'a' + 10);
    return 255;
}
static uint8_t css_color(const uint8_t *s, uint32_t n, uint32_t *out)
{
    static const struct { const char *name; uint32_t color; } named[] = {
        {"black",0x000000},{"white",0xffffff},{"red",0xff0000},{"green",0x008000},
        {"blue",0x0000ff},{"yellow",0xffff00},{"orange",0xffa500},{"purple",0x800080},
        {"gray",0x808080},{"grey",0x808080},{"silver",0xc0c0c0},{"navy",0x000080},
        {"teal",0x008080},{"lime",0x00ff00},{"aqua",0x00ffff},{"fuchsia",0xff00ff},
        {"maroon",0x800000},{"olive",0x808000}
    };
    if (n && s[0] == '#' && (n == 4 || n == 7)) {
        uint32_t v = 0; for (uint32_t i = 1; i < n; i++) { uint8_t x = css_hex(s[i]); if (x == 255) return 0; v = (v << 4) | x; }
        if (n == 4) v = ((v & 0xf00U) << 12) | ((v & 0xf00U) << 8) | ((v & 0x0f0U) << 8) | ((v & 0x0f0U) << 4) | ((v & 0x00fU) << 4) | (v & 0x00fU);
        *out = v; return 1;
    }
    for (uint32_t i = 0; i < sizeof(named)/sizeof(named[0]); i++) if (css_equal(s,n,named[i].name)) { *out = named[i].color; return 1; }
    return 0;
}
static void css_declarations(const uint8_t *s, uint32_t n, struct CssRule *r)
{
    uint32_t i = 0;
    while (i < n) {
        uint32_t a, b, v, end, c;
        while (i < n) {
            if (css_space(s[i]) || s[i] == ';') { i++; continue; }
            if (i + 1 < n && s[i] == '/' && s[i+1] == '*') {
                i += 2; while (i + 1 < n && !(s[i] == '*' && s[i+1] == '/')) i++;
                if (i + 1 < n) i += 2; else i = n;
                continue;
            }
            break;
        }
        a = i; while (i < n && s[i] != ':' && s[i] != ';') i++; b = i;
        while (b > a && css_space(s[b-1])) b--;
        if (i >= n) break;
        if (s[i++] != ':') continue;
        while (i < n && css_space(s[i])) i++;
        v = i;
        while (i < n && s[i] != ';') i++;
        end = i;
        while (end > v && css_space(s[end-1])) end--;
        if (css_equal(s+a,b-a,"color") && css_color(s+v,end-v,&c)) { r->fg=c; r->set|=1U; }
        else if ((css_equal(s+a,b-a,"background-color") || css_equal(s+a,b-a,"background")) && css_color(s+v,end-v,&c)) { r->bg=c; r->set|=2U; }
        else if (css_equal(s+a,b-a,"font-weight")) {
            if (css_equal(s+v,end-v,"bold") || css_equal(s+v,end-v,"700") || css_equal(s+v,end-v,"800") || css_equal(s+v,end-v,"900")) { r->bold=2; r->set|=4U; }
            else if (css_equal(s+v,end-v,"normal") || css_equal(s+v,end-v,"400")) { r->bold=1; r->set|=4U; }
        }
    }
}
static void css_sheet(const uint8_t *s, uint32_t n)
{
    uint32_t i=0;
    if (n > CSS_SHEET_LIMIT) return;
    while (i < n) {
        uint32_t a,b,body,end;
        while (i<n) {
            if (css_space(s[i])) { i++; continue; }
            if (i+1<n && s[i]=='/' && s[i+1]=='*') { i+=2; while (i+1<n && !(s[i]=='*' && s[i+1]=='/')) i++; if (i+1<n) i+=2; else i=n; continue; }
            break;
        }
        a=i; while (i<n && s[i]!='{' && s[i]!=';') i++;
        if (i>=n) break;
        if (s[i]==';') { i++; continue; }
        b=i++; body=i;
        { uint32_t depth=1; while (i<n && depth) { if(s[i]=='{') depth++; else if(s[i]=='}') depth--; i++; } if(depth) break; }
        end=i-1;
        if (a>=b || s[a]=='@') continue;
        while (a < b) {
            uint32_t x=a,y; struct CssRule r={0};
            while (x<b && (css_space(s[x]) || s[x]==',')) x++;
            y=x; while (y<b && s[y]!=',') y++; a=y+1;
            while(y>x && css_space(s[y-1])) y--;
            if (y==x || y-x>=sizeof(r.selector)) continue;
            r.specificity = s[x]=='#' ? 100 : s[x]=='.' ? 10 : 1;
            for(uint32_t k=x;k<y;k++) {
                uint8_t ch=s[k];
                if (!((ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||ch=='-'||ch=='_'||(k==x&&(ch=='.'||ch=='#')))) { x=y; break; }
                r.selector[k-x]=(char)(r.specificity == 1 ? lower((char)ch) : ch);
            }
            if(x==y) continue;
            r.selector[y-x]=0; css_declarations(s+body,end-body,&r);
            if(r.set && css_rule_count<CSS_RULE_LIMIT) css_rules[css_rule_count++]=r;
        }
    }
}
/* Attribute values here allow spaces; the URL extractor remains stricter. */
static uint8_t css_attribute(uint32_t start,uint32_t end,const char *wanted,char *out,uint32_t capacity)
{
    uint32_t i=start;
    while(i<end) {
        uint32_t a,b,v,k=0; uint8_t q=0;
        while(i<end && (css_space(html[i]) || html[i]=='/')) i++;
        a=i; while(i<end && !css_space(html[i]) && html[i]!='=' && html[i]!='/' && html[i]!='>') i++; b=i;
        if(i==a) { i++; continue; }
        while(i<end && css_space(html[i])) i++;
        if(i>=end || html[i]!='=') continue;
        i++; while(i<end && css_space(html[i])) i++;
        if(i<end && (html[i]=='\'' || html[i]=='"')) q=html[i++];
        v=i; while(i<end && (q ? html[i]!=q : !css_space(html[i]) && html[i]!='>')) i++;
        if(name_is(a,b-a,wanted)) {
            while(v<i && k+1<capacity) out[k++]=(char)html[v++];
            if(v<i) return 0;
            out[k]=0; return 1;
        }
        if(q && i<end) i++;
    }
    return 0;
}
static uint8_t css_same_origin(const char *a,const char *b)
{
    uint32_t i=0, j=0;
    while(a[i] && a[i]!=':') i++;
    while(b[j] && b[j]!=':') j++;
    if(i!=j || !i || a[i]!=':' || b[j]!=':' || a[i+1]!='/' || a[i+2]!='/' || b[j+1]!='/' || b[j+2]!='/') return 0;
    i+=3; j+=3;
    for(uint32_t k=0;k<i;k++) if(lower(a[k])!=lower(b[k])) return 0;
    while(a[i] && a[i]!='/' && a[i]!='?' && a[i]!='#' && b[j] && b[j]!='/' && b[j]!='?' && b[j]!='#') {
        if(lower(a[i++])!=lower(b[j++])) return 0;
    }
    return (!a[i] || a[i]=='/' || a[i]=='?' || a[i]=='#') && (!b[j] || b[j]=='/' || b[j]=='?' || b[j]=='#');
}
static uint8_t css_is_stylesheet(const char *s)
{
    uint32_t i=0;
    while(s[i]) {
        uint32_t a; while(css_space((uint8_t)s[i])) i++; a=i;
        while(s[i] && !css_space((uint8_t)s[i])) i++;
        if(css_equal((const uint8_t *)s+a,i-a,"stylesheet")) return 1;
    }
    return 0;
}
static uint8_t resolve_url(const char *,const char *,char [ADDRESS_LIMIT+1],uint8_t);
static void css_collect(uint32_t length)
{
    uint32_t i=0, fetched=0; uint8_t script=0;
    css_rule_count=0;
    while(i<length) {
        uint32_t start,n,attrs,end; uint8_t close=0,q=0;
        if(html[i++]!='<') continue;
        if(i+2<length && html[i]=='!' && html[i+1]=='-' && html[i+2]=='-') {
            i+=3; while(i+2<length && !(html[i]=='-' && html[i+1]=='-' && html[i+2]=='>')) i++;
            if(i+2<length) i+=3; else i=length; continue;
        }
        if(i<length && html[i]=='/') { close=1;i++; }
        while(i<length && css_space(html[i])) i++;
        start=i; while(i<length && ((html[i]>='a'&&html[i]<='z')||(html[i]>='A'&&html[i]<='Z')||(html[i]>='0'&&html[i]<='9'))) i++;
        n=i-start;attrs=i;
        while(i<length) { uint8_t ch=html[i++]; if(q) { if(ch==q) q=0; } else if(ch=='\''||ch=='"') q=ch; else if(ch=='>') break; }
        end=(i && html[i-1]=='>') ? i-1 : i;
        if(name_is(start,n,"script")) { script=!close;continue; }
        if(script) continue;
        if(!close && name_is(start,n,"style")) {
            uint32_t body=i,j=i;
            while(j+7<length) { if(html[j]=='<' && html[j+1]=='/' && name_is(j+2,5,"style") && (css_space(html[j+7]) || html[j+7]=='>')) break; j++; }
            if(j+7<length) { css_sheet(html+body,j-body); i=j; }
            else i=length;
        } else if(!close && name_is(start,n,"link") && fetched<2 && api && download_api_available) {
            char rel[64],href[ADDRESS_LIMIT+1],url[ADDRESS_LIMIT+1],base[ADDRESS_LIMIT+1];
            if(css_attribute(attrs,end,"rel",rel,sizeof(rel)) && css_is_stylesheet(rel) &&
               attribute(attrs,end,"href",href,sizeof(href)) && resolve_url(address,href,url,1) &&
               resolve_url(address,"/",base,1) && css_same_origin(base,url)) {
                struct NetHttpResult sheet_response; uint8_t *buffer=api->http_scratch(0); fetched++;
                if(buffer && api->http_get(url,&sheet_response,buffer,CSS_SHEET_LIMIT)==NET_OK && sheet_response.status[9]=='2' &&
                   !sheet_response.truncated && sheet_response.body_length==sheet_response.body_total && sheet_response.body_length<=CSS_SHEET_LIMIT)
                    css_sheet(buffer,sheet_response.body_length);
            }
        }
    }
}
static uint8_t css_token_contains(const char *list,const char *name)
{
    uint32_t i=0,n=0; while(name[n]) n++;
    while(list[i]) { uint32_t a; while(css_space((uint8_t)list[i])) i++; a=i; while(list[i] && !css_space((uint8_t)list[i])) i++;
        if(i-a==n) { uint32_t j=0;while(j<n && list[a+j]==name[j])j++;if(j==n)return 1; }
    } return 0;
}
static void css_palette_update(void)
{
    uint32_t i;
    for(i=0;i<css_palette_count;i++) if(css_palette[i].fg==css_current.fg && css_palette[i].bg==css_current.bg && css_palette[i].bold==css_current.bold && css_palette[i].has_fg==css_current.has_fg) break;
    if(i==css_palette_count && i<CSS_PALETTE_LIMIT) css_palette[css_palette_count++]=css_current;
    css_current_index=(uint8_t)(i<CSS_PALETTE_LIMIT ? i : 0);
}
static void css_enter(uint32_t tag_start,uint32_t tag_len,uint32_t attrs,uint32_t end)
{
    char id[64]={0},classes[128]={0},inline_style[512]; uint8_t priority[3]={0,0,0};
    css_attribute(attrs,end,"id",id,sizeof(id)); css_attribute(attrs,end,"class",classes,sizeof(classes));
    if(css_depth<CSS_DEPTH_LIMIT && !css_overflow) { css_stack[css_depth].tag=css_hash(html+tag_start,tag_len); css_stack[css_depth++].value=css_current; }
    else { css_overflow++; return; }
    for(uint32_t i=0;i<css_rule_count;i++) {
        struct CssRule *r=&css_rules[i]; const char *sel=r->selector; uint8_t match=0;
        if(*sel=='#') match=css_token_contains(id,sel+1);
        else if(*sel=='.') match=css_token_contains(classes,sel+1);
        else match=name_is(tag_start,tag_len,sel);
        if(!match) continue;
        if((r->set&1U)&&r->specificity>=priority[0]) {css_current.fg=r->fg;css_current.has_fg=1;priority[0]=r->specificity;}
        if((r->set&2U)&&r->specificity>=priority[1]) {css_current.bg=r->bg;priority[1]=r->specificity;}
        if((r->set&4U)&&r->specificity>=priority[2]) {css_current.bold=r->bold;priority[2]=r->specificity;}
    }
    if(css_attribute(attrs,end,"style",inline_style,sizeof(inline_style))) {
        struct CssRule r={0};uint32_t len=0;while(inline_style[len])len++;css_declarations((const uint8_t *)inline_style,len,&r);
        if(r.set&1U){css_current.fg=r.fg;css_current.has_fg=1;} if(r.set&2U)css_current.bg=r.bg; if(r.set&4U)css_current.bold=r.bold;
    }
    if(name_is(tag_start,tag_len,"body")) css_page_background=css_current.bg;
    css_palette_update();
}
static void css_leave(uint32_t start,uint32_t len)
{
    uint32_t hash=css_hash(html+start,len),i=css_depth;
    if(css_overflow) {css_overflow--;return;}
    while(i && css_stack[i-1].tag!=hash) i--;
    if(i) {css_current=css_stack[i-1].value;css_depth=i-1;css_palette_update();}
}
static uint8_t css_void(uint32_t start,uint32_t len)
{
    return name_is(start,len,"br") || name_is(start,len,"hr") || name_is(start,len,"img") || name_is(start,len,"link") || name_is(start,len,"meta") || name_is(start,len,"input") || name_is(start,len,"source") || name_is(start,len,"wbr");
}
static void css_reset(void)
{
    css_depth=css_overflow=css_palette_count=0; css_page_background=WHITE;
    css_current=(struct CssValue){INK,WHITE,0,0};css_palette_update();
}
