// Adapted for Horizon PC from ApertumOS Unix 0.7.0.3-prev test_unix_host.c
#define strlen host_unused_strlen_prototype
#include "compat/string.h"
#undef strlen
#ifdef APERTUM_SHELL_STRESS
// Let the host runtime own the names intercepted by its sanitizers.
#define strlen aos_strlen
#define memcpy aos_memcpy
#define memcmp aos_memcmp
#define memset aos_memset
#define memmove aos_memmove
#endif
#define APERTUM_LIVE 1
#include "kernel.c"

extern int printf(const char *, ...);
static int checks;
#define CHECK(t) do { checks++; if (!(t)) { \
 printf("FAIL line %d: %s (%s)\n",__LINE__,#t,logbuf[LOG_ROWS-1]); return 1; } } while (0)
#define RUN(s) do { memset(logbuf,0,sizeof logbuf); CHECK(unixRun(s)); } while (0)
#define LAST(s) CHECK(eq(logbuf[LOG_ROWS-1],s))
#define FILE_IS(path,data) do { int ix = shText(path); CHECK(ix >= 0 && eq(files[ix],data)); } while (0)

#ifdef APERTUM_SHELL_STRESS
static U rnd32(void) {
  static U state = 0x7efe;
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}
static void stress(void) {
  char cmd[LINE], *args[]={"~","/","/dev/null","/proc",">","<","|","cat","grep","head","tail","sort","uniq","a","b","wc","-","\t"," ","\"","'","\\","foobar","..", "aaa","-n","-r","-a","0"};
  for(int i=0;i<200000;i++){
    cmd[0]=0;
    int n = i < 1000 ? 255 : (rnd32()%40)+1;
    for(int j=0;j<n;j++){
      int k=i==0?0:rnd32()%(sizeof(args)/sizeof(args[0]));
      strlcat(cmd,args[k],LINE);
      if(!i || (rnd32()&1))strlcat(cmd," ",LINE);
    }
    char *p=cmd;
    while(*p && !shParse(&p)){}
    if(i<5000) unixRun(cmd);
  }
  printf("PASS stress: 200000 parses and 5000 dispatches\n");
}
#endif

int main(void) {
  copy(names[0],"welcome.txt");
  copy(files[0],"Hello");
  loadVolume();
  unixInit();
  homeInit();
  for(int k=0;k<N;k++)order[k]=k;
  int pkg=resolve("/inbox/counter.ospkg");
  CHECK(pkg>0 && installPkg(pkg));
  int app=installed("counter");
  CHECK(app>0&&activatePackage(app));
  int a=front();CHECK(a==BUILTIN);
  U pid=proc[a].pid;
  changeDesk(1);
  CHECK(activatePackage(app)&&desk==0&&front()==a&&pid==proc[a].pid&&!win[a+1].active);
  CHECK(spawn(app)&&front()==a+1);
  closeApp(a+1);closeApp(a);
  RUN("echo router > notes.txt");
  RUN("echo switch >> notes.txt");
  RUN("echo router >> notes.txt");
  RUN("echo server >> notes.txt");
  CHECK(mounted && cwd == homeDir() && syncVolume());
  RUN("pwd"); LAST("/home/guest");
  RUN("whoami"); LAST("guest");
  RUN("id -u"); LAST("1000");
  RUN("cat notes.txt | sort | uniq -c > summary");
  FILE_IS("summary","2 router\n1 server\n1 switch\n");
  RUN("echo unix>a");
  RUN("echo two >>a");
  RUN("cat a|grep unix"); LAST("unix");
  RUN("wc -l a"); LAST("2");
  RUN("wc -lwc < a"); LAST("2 2 9");
  RUN("cat < a|sort -r|uniq -c>counts"); FILE_IS("counts","1 unix\n1 two\n");
  RUN("cat a a | sort | uniq -c > sorted"); FILE_IS("sorted","2 two\n2 unix\n");
  RUN("cat a a|sort -ru|head -n 1"); LAST("unix");
  RUN("cat a a|sort -u|tail -n 1"); LAST("unix");
  RUN("cat a a|sort -u|tail -n 0|wc -l"); LAST("0");
  RUN("grep -inv UNIX a"); LAST("2:two");
  RUN("echo Привет | grep -i ПРИВЕТ"); LAST("Привет");
  RUN("echo 'a | b >> c' > \"тест 1\""); FILE_IS("тест 1","a | b >> c\n");
  RUN("echo hello\\ world > test\\ path"); FILE_IS("test path","hello world\n");
  RUN("echo -n hi > a"); RUN("echo -n ' there' >> a"); FILE_IS("a","hi there");
  RUN("cat a > a"); FILE_IS("a","hi there");
  RUN("cat a >> a"); FILE_IS("a","hi therehi there");
  RUN("cat a b > a"); FILE_IS("a","hi therehi there");
  RUN("echo damaged > a|cat"); FILE_IS("a","hi therehi there");
  RUN("echo damaged > a > b"); FILE_IS("a","hi therehi there");
  RUN("echo damaged > 'a"); FILE_IS("a","hi therehi there");
  RUN("cat <missing >a"); FILE_IS("a","hi therehi there");
  RUN("echo ok | bogus >a"); FILE_IS("a","hi therehi there");
  RUN("rm a | cat"); FILE_IS("a","hi therehi there");
  RUN("touch a"); FILE_IS("a","hi therehi there");
  RUN("mkdir 'test dir'"); RUN("cd 'test dir'");
  RUN("pwd"); LAST("/home/guest/test dir");
  RUN("cp ~/a ."); FILE_IS("a","hi therehi there");
  RUN("mv a ../b"); FILE_IS("../b","hi therehi there");
  RUN("cd /"); RUN("cd -"); RUN("pwd"); LAST("/home/guest/test dir");
  RUN("cd ~"); RUN("echo OK > ~/test\\ dir/c");
  RUN("rmdir 'test dir'"); LAST("rmdir: directory not empty");
  RUN("rm 'test dir/c'"); RUN("rmdir 'test dir'"); CHECK(resolve("test dir") < 0);
  RUN("echo OK > .hidden"); RUN("ls | grep hidden | wc -l"); LAST("0");
  RUN("ls -a | grep hidden | wc -l"); LAST("1");
  RUN("echo hi > /apps/bad"); CHECK(resolve("/apps/bad") < 0);
  RUN("echo hi > /inbox/bad"); CHECK(resolve("/inbox/bad") < 0);
  int big = create(cwd,"big",TXT);
  CHECK(big > 0);
  memset(files[big],10,CAP-1);
  RUN("cat big big > a"); FILE_IS("a","hi therehi there");
  RUN("echo no >>big"); CHECK(length(files[big]) == CAP-1);
  RUN("sort big | uniq -c"); LAST("131071 ");
  RUN("cat big | sort -u | wc -l"); LAST("1");
  RUN("cat big | grep -n '' > a"); FILE_IS("a","hi therehi there");
  CHECK(!unixRun("help"));
  CHECK(!unixRun("net test"));
  CHECK(syncVolume());
#ifdef APERTUM_SHELL_STRESS
  stress();
  CHECK(syncVolume());
#endif
  printf("PASS %d checks including A1 single instance and Unix command streams\n",checks);
  return 0;
}
