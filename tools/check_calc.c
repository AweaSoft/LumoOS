#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../apps/calc.c"
static uint32_t random_state=1234567;
static uint32_t rnd(void){random_state^=random_state<<13;random_state^=random_state>>17;random_state^=random_state<<5;return random_state;}
static void type(const char *s){while(*s)keypress(*s++);}
int main(void)
{
    int32_t got;char text[20];
    reset();type("12.345+7.655=");assert(accumulator==20000 && !failed);format_value(accumulator,text);assert(!strcmp(text,"20"));
    reset();type("3/2=");assert(accumulator==1500 && !failed);format_value(accumulator,text);assert(!strcmp(text,"1.5"));
    reset();type("2~*3=");assert(accumulator==-6000 && !failed);
    reset();type("1/0=");assert(failed && !strcmp(notice,"DIVIDE BY ZERO - PRESS C"));keypress('c');assert(!failed);
    reset();type("2147483.647+0.001=");assert(failed);
    reset();type(".1234");assert(!strcmp(entry,".123"));
    reset();type("123");keypress(8);assert(!strcmp(entry,"12"));
    for (int i=0;i<100000;i++) {
        int32_t a=(int32_t)rnd(),b=(int32_t)rnd();char op="+-*/"[rnd()%4];int64_t ref;
        if (op=='+')ref=(int64_t)a+b;else if(op=='-')ref=(int64_t)a-b;
        else if(op=='*')ref=((int64_t)a*b)/1000;else {if(!b)continue;ref=((int64_t)a*1000)/b;}
        int ok=calculate(a,b,op,&got);
        if(ref<INT32_MIN||ref>INT32_MAX)assert(!ok);else assert(ok && got==ref);
    }
    puts("PASS calculator decimal arithmetic, divide by zero, overflow, edits and 100000 randomized cases");
}
