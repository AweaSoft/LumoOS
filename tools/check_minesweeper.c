#include <assert.h>
#include <stdio.h>
#include "../apps/minesweeper.c"
int main(void) {
 for (uint32_t seed=1;seed<=10000;seed++) {
  new_game(seed);
  uint32_t mines=0;
  for(int y=0;y<8;y++) for(int x=0;x<8;x++) {
   int i=y*8+x, expected=0; mines+=board[i].mine;
   for(int dy=-1;dy<=1;dy++) for(int dx=-1;dx<=1;dx++) {
    int xx=x+dx,yy=y+dy;
    if((dx||dy)&&xx>=0&&xx<8&&yy>=0&&yy<8) expected+=board[yy*8+xx].mine;
   }
   assert(board[i].count==expected && !board[i].open && !board[i].flagged);
  }
  assert(mines==10 && opened==0 && flags==0 && game_state==PLAYING);
  for(int i=0;i<11;i++) toggle_flag(i);
  assert(flags==10 && !board[10].flagged);
  open_cell(0); assert(!board[0].open);
  for(int i=0;i<10;i++) toggle_flag(i);
  assert(flags==0);
  for(int i=0;i<64;i++) if(!board[i].mine) open_cell(i);
  assert(game_state==WON && opened==54);
  for(int i=0;i<64;i++) if(board[i].mine) {open_cell(i);assert(game_state==WON);break;}
  new_game(seed+23);
  for(int i=0;i<64;i++) if(board[i].mine) {open_cell(i);assert(game_state==LOST && board[i].open);break;}
 }
 puts("PASS 10000 layouts, neighbours, flag limit, flood fill, win/loss and reset");
}
