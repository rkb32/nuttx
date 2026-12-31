/* fatren DIR: renames between two spellings of the same FAT file */
#include <nuttx/config.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <stdlib.h>
#include <sys/stat.h>
#include "fsutils/mkfatfs.h"

#ifdef CONFIG_FAT_LFN
#  define LFN 1
#else
#  define LFN 0
#endif
#ifdef CONFIG_FAT_LCNAMES
#  define LC 1
#else
#  define LC 0
#endif

static const char *g_dir;
static int g_bad;
static int g_n;

static const char *p(const char *n)
{
  static char b[4][200];
  static int i;
  i = (i + 1) & 3;
  snprintf(b[i], sizeof(b[i]), "%s/%s", g_dir, n);
  return b[i];
}

static void check(const char *what, int ok)
{
  g_n++;
  if (!ok)
    {
      g_bad++;
      printf("FATREN BAD %s (errno %d)\n", what, errno);
    }
}

static int put(const char *n, const char *data)
{
  int fd = open(p(n), O_WRONLY | O_CREAT | O_TRUNC, 0666);
  int ok;
  if (fd < 0) return 0;
  ok = write(fd, data, strlen(data)) == (ssize_t)strlen(data);
  return close(fd) == 0 && ok;
}

static int has(const char *n, const char *data)
{
  char b[100];
  int fd = open(p(n), O_RDONLY);
  ssize_t r;
  if (fd < 0) return 0;
  r = read(fd, b, sizeof(b));
  close(fd);
  return r == (ssize_t)strlen(data) && !memcmp(b, data, r);
}

/* entries of a directory equal to name (exact), and ignoring the case */

static void count(const char *d, const char *n, int *exact, int *any)
{
  DIR *dp = opendir(d);
  struct dirent *e;
  *exact = *any = 0;
  while (dp && (e = readdir(dp)))
    {
      *exact += !strcmp(e->d_name, n);
      *any += !strcasecmp(e->d_name, n);
    }
  if (dp) closedir(dp);
}

static void ren(const char *a, const char *b, int shown)
{
  char w[80];
  int exact;
  int any;
  int ret = rename(p(a), p(b));
  snprintf(w, sizeof(w), "%s -> %s returns 0", a, b);
  check(w, ret == 0);
  count(g_dir, b, &exact, &any);
  snprintf(w, sizeof(w), "%s -> %s listed once (exact %d any %d)", a, b, exact, any);
  check(w, any == 1 && (!shown || exact == 1));
}

int main(int argc, char *argv[])
{
  char a[40];
  char b[40];
  char root[100];
  struct stat st;
  int fd;
  int i;
  int full;

  if (argc < 2) return 2;

  /* fatren mk TYPE: format with one sector per cluster */

  if (argc > 2 && !strcmp(argv[1], "mk"))
    {
      struct fat_format_s fmt = FAT_FORMAT_INITIALIZER;
      fmt.ff_fattype = atoi(argv[2]);
      fmt.ff_clustshift = fmt.ff_fattype == 12 ? 0xff : 0;
      fmt.ff_rootdirentries = 128;
      i = mkfatfs("/dev/ram7", &fmt);
      printf("FATREN MKFS %d ret %d errno %d\n", fmt.ff_fattype, i, i ? errno : 0);
      return i != 0;
    }

  /* fatren pc: a card written on a PC, where NoteMe.md has the short name
   * NOTEME.MD and not NOTEME~1.MD
   */

  if (!strcmp(argv[1], "pc"))
    {
      int ex;
      int any;
      g_dir = "/mnt";
      check("pc files are there", has("NoteMe.md", "note") && has("GAPNAM.MD", "gap"));
      ren("NoteMe.md", "NOTEME.MD", 1);
      check("pc content", has("NOTEME.MD", "note"));
      ren("PhotoS", "PHOTOS", 1);
      check("pc directory content", has("PHOTOS/In.txt", "inside"));
      check("pc GAPNAM.MD -> gapnam.md returns 0", rename(p("GAPNAM.MD"), p("gapnam.md")) == 0);
      check("pc short to short content", has("gapnam.md", "gap"));
      count(g_dir, "gapnam.md", &ex, &any);
      check("pc short to short listed once", any == 1);
      printf("FATREN NOTE short to short shows the new name: %d\n", ex);
      printf("FATREN PCDONE lfn %d lcnames %d checks %d bad %d\n", LFN, LC, g_n, g_bad);
      return g_bad != 0;
    }

  root[0] = 0;
  strncat(root, argv[1], sizeof(root) - 1);
  g_dir = root;

  put("readme.txt", "precious");
  ren("readme.txt", "README.TXT", 1);
  check("content after upper", has("README.TXT", "precious"));
  ren("README.TXT", "readme.txt", LFN || LC);
  check("content after lower", has("readme.txt", "precious"));
  unlink(p("readme.txt"));

  put("ReadMe.md", "mixed");
  ren("ReadMe.md", "README.MD", 1);
  check("content after mixed", has("README.MD", "mixed"));
  unlink(p("README.MD"));

  if (LFN)
    {
      put("MyLongFileName.txt", "long");
      ren("MyLongFileName.txt", "MYLONGFILENAME.TXT", 1);
      check("content after long", has("MYLONGFILENAME.TXT", "long"));
      unlink(p("MYLONGFILENAME.TXT"));
    }

  mkdir(p("photos"), 0777);
  put("photos/x", "in dir");
  ren("photos", "PHOTOS", 1);
  check("directory content", has("PHOTOS/x", "in dir"));
  mkdir(p("empty"), 0777);
  ren("empty", "EMPTY", 1);
  check("empty directory is still there", stat(p("EMPTY"), &st) == 0 && S_ISDIR(st.st_mode));
  check("directory onto the mount point fails", rename(p("PHOTOS"), root) < 0);
  check("directory survives that", has("PHOTOS/x", "in dir"));

  /* open handle */

  fd = open(p("open.txt"), O_RDWR | O_CREAT, 0666);
  check("open", fd >= 0 && write(fd, "one", 3) == 3);
  ren("open.txt", "OPEN.TXT", 1);
  check("write after rename", write(fd, "two", 3) == 3 && close(fd) == 0);
  check("open content", has("OPEN.TXT", "onetwo"));
  unlink(p("OPEN.TXT"));

  /* controls: ordinary renames */

  put("a1.txt", "aaa");
  ren("a1.txt", "b1.txt", LFN || LC);
  check("control move", has("b1.txt", "aaa") && access(p("a1.txt"), 0) < 0);
  put("c1.txt", "ccc");
  ren("c1.txt", "b1.txt", LFN || LC);
  check("control replace", has("b1.txt", "ccc") && access(p("c1.txt"), 0) < 0);
  put("same.txt", "s");
  check("same name", rename(p("same.txt"), p("same.txt")) == 0 && has("same.txt", "s"));
  unlink(p("b1.txt"));
  unlink(p("same.txt"));

  /* many names, so that long names cross sectors and clusters */

  mkdir(p("sub"), 0777);
  strcat(root, "/sub");
  for (i = 0; i < 70; i++)
    {
      snprintf(a, sizeof(a), "%s%d.txt", i % 3 ? "aBc" : "x", i);
      check("many create", put(a, a));
    }

  for (i = 0; i < 70; i++)
    {
      snprintf(a, sizeof(a), "%s%d.txt", i % 3 ? "aBc" : "x", i);
      snprintf(b, sizeof(b), "%s%d.TXT", i % 3 ? "ABC" : "X", i);
      ren(a, b, 1);
    }

  for (i = 0; i < 70; i++)
    {
      snprintf(a, sizeof(a), "%s%d.txt", i % 3 ? "aBc" : "x", i);
      snprintf(b, sizeof(b), "%s%d.TXT", i % 3 ? "ABC" : "X", i);
      check("many content", has(b, a));
    }

  *strrchr(root, '/') = 0;

  /* full directory (the FAT12/16 root has a fixed size) */

  put("keep.txt", "keep me");
  for (i = 0; i < 600 && put((snprintf(a, sizeof(a), "F%d", i), a), ""); i++);
  full = i;
  if (LFN && !LC && full < 600)
    {
      /* Two different names here, so this needs a free entry and must fail */

      check("full directory: rename fails", rename(p("keep.txt"), p("KEEP.TXT")) < 0);
      check("full directory: file is kept", has("keep.txt", "keep me"));
    }
  else
    {
      ren("keep.txt", "KEEP.TXT", 1);
      check("full directory content", has("KEEP.TXT", "keep me"));
    }

  printf("FATREN DONE lfn %d lcnames %d files until full %d checks %d bad %d\n", LFN, LC, full, g_n, g_bad);
  return g_bad != 0;
}
