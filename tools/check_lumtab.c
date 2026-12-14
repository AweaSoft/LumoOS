#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/fs.c"
#include "../apps/lumtab.c"
static int fail_write;
static int32_t test_write(const char *path, const void *buffer, uint32_t size) {
 if (fail_write) return FS_NO_SPACE;
 return fs_write(path,buffer,size);
}
int main(void) {
 struct LxeApi fake={0};fake.fs_read=fs_read;fake.fs_write=test_write;fake.fs_create=fs_create;fake.fs_remove=fs_remove;api=&fake;
 fs_init();copy_name(filename,"new.txt");filename_length=7;associated_name[0]=0;focus=FOCUS_TEXT;dirty=0;pending=0;length=0;
 text_editor=(struct TextEdit){text,&length,LIMIT,0,0};name_editor=(struct TextEdit){filename,&filename_length,NAME_LIMIT,filename_length,filename_length};
 edit_key('H');edit_key('i');edit_key(10);edit_key('X');edit_key(8);
 assert(length==3 && !memcmp(text,"Hi\n",3) && dirty);
 save_file();assert(!dirty && fs_read("new.txt",staging,16)==3 && !memcmp(staging,"Hi\n",3));
 edit_key('A');assert(dirty);clear_text();assert(length==4 && pending==PENDING_CLEAR);clear_text();assert(length==0 && dirty);
 open_file();assert(pending==PENDING_OPEN && length==0);open_file();assert(length==3 && !memcmp(text,"Hi\n",3) && !dirty);
 assert(fs_create("other.txt")==FS_OK);assert(fs_write("other.txt","original",8)==FS_OK);
 copy_name(filename,"other.txt");save_file();assert(pending==PENDING_SAVE && fs_read("other.txt",staging,16)==8 && !memcmp(staging,"original",8));
 save_file();assert(fs_read("other.txt",staging,16)==3 && !memcmp(staging,"Hi\n",3));
 edit_key('Z');copy_name(filename,"missing.txt");open_file();assert(pending==PENDING_OPEN);open_file();assert(length==4 && dirty && !memcmp(text,"Hi\nZ",4));
 assert(fs_create("bad.txt")==0);assert(fs_write("bad.txt","\1",1)==0);copy_name(filename,"bad.txt");open_file();open_file();assert(length==4 && dirty);
 assert(fs_create("big.txt")==0);memset(staging,'X',LIMIT+1);assert(fs_write("big.txt",staging,LIMIT+1)==0);
 copy_name(filename,"big.txt");open_file();open_file();assert(length==4 && dirty && !memcmp(text,"Hi\nZ",4));
 copy_name(filename,"fail.txt");fail_write=1;save_file();assert(fs_read("fail.txt",staging,1)==FS_NOT_FOUND && dirty);fail_write=0;
 assert(!close_requested() && pending==PENDING_CLOSE);assert(close_requested());
 memset(text,'a',LIMIT);length=LIMIT;text_editor.cursor=text_editor.anchor=length;layout(1);assert(line_count==158 && first_line==139);
 memset(text,'\n',LIMIT);text_editor.cursor=text_editor.anchor=length;layout(1);assert(line_count==8193 && first_line==8193-ROWS && line_start[8192]==8192);
 puts("PASS create, save, confirm overwrite, open, clear, rollback, close, wrapping, 8192 lines");
}
