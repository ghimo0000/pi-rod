/* rod -- the switchboard of pi-rod.
 *
 * The master directs up to four pi lanes that write code at the same time.
 * rod gives each lane its own copy of the repository, keeps the history of
 * what the master accepted, and carries every message on a single board.
 * One C file, libc and the git command, macOS only (it needs APFS clones).
 *
 * BASE. The repository the user sees is the "real tree". What the master has
 * accepted is the "base": a chain of commits in a private repository,
 * tmp/pi-rod/git, which borrows the user's objects and never writes in the
 * user's .git. A base commit holds every file git doesn't ignore, plus the
 * master's own files in the working folder (project.md, briefs, checks), so
 * that a check fixed by the master reaches the lanes like any other change.
 * Commits are by "master" or by "lane X": the history says who wrote what.
 *
 * CLONES. Each lane works in tmp/pi-rod/lanes/X, a git worktree of the
 * private repository filled with clonefile(2). APFS shares the data with the
 * original until a file is written, so the copy is free and fast (0.6 s for
 * 19,000 files on a real project). Ignored files are cloned too: the lane
 * finds node_modules and build outputs ready. The clone's HEAD is the base it
 * started from, so `git status` in the clone shows only the lane's work.
 * At the end of every turn rod records the clone on refs/lanes/X: anything
 * that changes in the clone after that was done by the master.
 *
 * PUBLISH. When the master accepts a lane's work, rod merges it into the
 * base and writes it into the real tree. The other clones stay where they
 * are: the lanes of a round work on separate files and don't need each
 * other's work, and a lane that gets it in the middle of a turn has to redo
 * its checks. A clone moves to the base when its lane starts a turn, and
 * also while it runs when the master runs `rod sync`: that is how a fix to a
 * contract or a check reaches a lane at once. Each time the lane reads which
 * files changed. If a lane's work collides with the base, rod leaves its clone
 * as it is and tells the master: what to do is the master's decision. When
 * the master publishes such a lane, rod brings the clone onto the base with
 * both versions of each colliding file between conflict markers, for the
 * master to settle there before publishing again.
 *
 * BOARD. Every event is one line of tmp/pi-rod/board, the text of the message
 * in tmp/pi-rod/msg/<seq>:
 *
 *     <seq> <time> <from> <to> <TYPE> <arg> <body>
 *     17 2026-12-11T02:01:17 A master HELP H1 msg/17
 *
 *   BRIEF, REPLY, CORRECTION, RESUME   master -> lane, start a turn
 *   NOTE        master -> lane   read by the lane while it works
 *   HELP        lane -> master   a help request (rod ask)
 *   START, EXIT lane -> master   a turn starts, ends (EXIT carries pi's answer)
 *   PUBLISH     rod -> all       a lane's work entered the base
 *   SYNC        rod -> lane      the lane's clone moved to a new base
 *               rod -> master    a lane's clone couldn't move
 *
 * The lane reads NOTE and SYNC in the line the counter (pi/meter.ts) appends
 * to every command result; the master reads the rest with `rod wait`. A lane
 * runs with ROD_LANE set: there only `rod ask` works. This is rod's rule, not
 * the system's: master and lanes are the same user.
 *
 * rod is a short-lived command: it doesn't bother freeing memory.
 */

#include <sys/types.h>
#include <sys/clonefile.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <libgen.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static char *Root;   /* the real tree */
static char *Dir;    /* the working folder, <Root>/tmp/pi-rod */
static char *Skill;  /* the skill's folder */

/* rod's own entries in the working folder: never in the base, never cloned */
static const char *Own[] = {"board", "msg", "git", "lanes", "sessions", "log", "run", "lock", NULL};

/* ============================== Utilities ================================ */

static void die(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "rod: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(1);
}

/* printf into a new string */
static char *fmt(const char *f, ...) {
    va_list ap;
    char *s;
    va_start(ap, f);
    if (vasprintf(&s, f, ap) < 0) die("out of memory");
    va_end(ap);
    return s;
}

/* a path inside the working folder */
static char *path(const char *name) {
    return fmt("%s/%s", Dir, name);
}

static int exists(const char *p) {
    struct stat st;
    return stat(p, &st) == 0;
}

/* A file named on the command line. A relative path starts from the project folder, not
 * from the current one: the master's shell may have moved into a lane's clone. */
static char *arg_file(const char *name) {
    return name[0] == '/' ? (char *)name : fmt("%s/%s", Root, name);
}

static char *read_all(FILE *fp) {
    size_t len = 0, cap = 4096, r;
    char *buf = malloc(cap);
    if (!buf) die("out of memory");
    while ((r = fread(buf + len, 1, cap - len - 1, fp)) > 0) {
        len += r;
        if (len == cap - 1 && !(buf = realloc(buf, cap *= 2))) die("out of memory");
    }
    buf[len] = '\0';
    return buf;
}

/* the whole file, or NULL if it can't be read */
static char *slurp(const char *file) {
    FILE *fp = fopen(file, "r");
    if (!fp) return NULL;
    char *text = read_all(fp);
    fclose(fp);
    return text;
}

/* writes the file all at once: readers see the old version or the new one */
static void spit(const char *file, const char *text) {
    char *tmp = fmt("%s.tmp", file);
    FILE *fp = fopen(tmp, "w");
    if (!fp || fputs(text, fp) == EOF || fclose(fp) != 0 || rename(tmp, file) != 0)
        die("can't write %s: %s", file, strerror(errno));
}

/* mkdir -p */
static void mkdirs(const char *p) {
    char *s = strdup(p);
    for (char *c = s + 1; ; c++) {
        if (*c != '/' && *c != '\0') continue;
        char end = *c;
        *c = '\0';
        if (mkdir(s, 0755) != 0 && errno != EEXIST) die("can't create %s: %s", s, strerror(errno));
        if (end == '\0') break;
        *c = '/';
    }
}

/* removes the final newline */
static char *chomp(char *s) {
    size_t n = strlen(s);
    if (n && s[n - 1] == '\n') s[n - 1] = '\0';
    return s;
}

static char *now(void) {
    static char buf[32];
    time_t t = time(NULL);
    strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%S", localtime(&t));
    return buf;
}

/* ================================= Git ===================================
 * Where a git command runs:
 *   REAL    the private repository on the real tree, with its own index
 *   HIST    the private repository alone
 *   USER    the user's repository, only to read where its files are
 *   a lane  the lane's clone
 * `index`, if not NULL, replaces the index git would use. */

#define REAL NULL
#define HIST "@hist"
#define USER "@user"

static char *clone_dir(const char *lane) {
    return fmt("%s/lanes/%s", Dir, lane);
}

static int vgit(const char *where, const char *index, char **out, va_list ap) {
    char *argv[32], *a;
    int argc = 0, fd[2], status;

    argv[argc++] = "git";
    while ((a = va_arg(ap, char *)) != NULL) {
        if (argc == 31) die("too many git arguments");
        argv[argc++] = a;
    }
    argv[argc] = NULL;

    if (out && pipe(fd) != 0) die("pipe: %s", strerror(errno));
    pid_t pid = fork();
    if (pid < 0) die("fork: %s", strerror(errno));
    if (pid == 0) {
        const char *cwd;
        unsetenv("GIT_DIR");
        unsetenv("GIT_WORK_TREE");
        unsetenv("GIT_INDEX_FILE");
        if (where == REAL || strcmp(where, HIST) == 0) {
            setenv("GIT_DIR", path("git"), 1);
            if (where == REAL) {
                setenv("GIT_WORK_TREE", Root, 1);
                setenv("GIT_INDEX_FILE", index ? index : path("git/real.index"), 1);
            }
            cwd = where == REAL ? Root : Dir;
        } else {
            cwd = strcmp(where, USER) == 0 ? Root : clone_dir(where);
            if (index) setenv("GIT_INDEX_FILE", index, 1);
        }
        if (chdir(cwd) != 0) {
            fprintf(stderr, "rod: can't enter %s\n", cwd);
            _exit(127);
        }
        if (out) {
            dup2(fd[1], 1);
            close(fd[0]);
            close(fd[1]);
        }
        execvp("git", argv);
        _exit(127);
    }
    if (out) {
        close(fd[1]);
        FILE *fp = fdopen(fd[0], "r");
        *out = read_all(fp);
        fclose(fp);
    }
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

/* runs git, returns its exit status; the output goes in *out if out isn't NULL */
static int git(const char *where, const char *index, char **out, ...) {
    va_list ap;
    va_start(ap, out);
    int status = vgit(where, index, out, ap);
    va_end(ap);
    return status;
}

/* runs git and returns its output; dies if git fails */
static char *gitout(const char *where, const char *index, ...) {
    va_list ap;
    char *out;
    va_start(ap, index);
    int status = vgit(where, index, &out, ap);
    va_end(ap);
    if (status != 0) die("a git command failed (exit %d): see the message above", status);
    return chomp(out);
}

/* the commit a ref points to, or NULL (also before the first launch, when there is no history) */
static char *ref(const char *name) {
    char *out;
    if (!exists(path("git"))) return NULL;
    if (git(HIST, NULL, &out, "rev-parse", "-q", "--verify", fmt("%s^{commit}", name), NULL) != 0)
        return NULL;
    return chomp(out);
}

static char *tree_of(const char *commit) {
    return gitout(HIST, NULL, "rev-parse", fmt("%s^{tree}", commit), NULL);
}

static char *commit(const char *tree, const char *parent, const char *author, const char *message) {
    setenv("GIT_AUTHOR_NAME", author, 1);
    setenv("GIT_AUTHOR_EMAIL", "rod@localhost", 1);
    setenv("GIT_COMMITTER_NAME", "rod", 1);
    setenv("GIT_COMMITTER_EMAIL", "rod@localhost", 1);
    if (parent) return gitout(HIST, NULL, "commit-tree", tree, "-p", parent, "-m", message, NULL);
    return gitout(HIST, NULL, "commit-tree", tree, "-m", message, NULL);
}

/* Three-way merge of two commits that share `base`. Returns the resulting
 * tree, or NULL on a collision, with the files involved in *conflicts and,
 * if `marked` isn't NULL, in *marked the tree that holds both versions of
 * those files between conflict markers. */
static char *merge(const char *base, const char *ours, const char *theirs, char **conflicts, char **marked) {
    char *out;
    int status = git(HIST, NULL, &out, "merge-tree", "--write-tree", "--name-only", "--no-messages",
                     fmt("--merge-base=%s", base), ours, theirs, NULL);
    char *nl = strchr(out, '\n');
    if (nl) *nl = '\0';
    if (status == 0) return out;
    if (status == 1) {
        *conflicts = nl ? nl + 1 : "";
        if (marked) *marked = out;
        return NULL;
    }
    die("git merge-tree failed");
    return NULL;
}

/* files changed between two commits or trees, one per line */
static char *changed(const char *from, const char *to) {
    return gitout(HIST, NULL, "diff", "--name-status", "--no-renames", from, to, NULL);
}

/* ================================ Board ================================== */

struct msg {
    long seq;
    char time[32], from[32], to[32], type[16], arg[64], body[64];
};

/* Appends an event to the board and returns its number. The line is written
 * with one write() under an exclusive lock, so no reader sees half of it. */
static long board_add(const char *from, const char *to, const char *type, const char *arg,
                      const char *text) {
    char *file = path("board"), buf[4096], *name = "-";
    long seq = 1;
    ssize_t r;
    int fd = open(file, O_RDWR | O_CREAT | O_APPEND, 0644);
    if (fd < 0 || flock(fd, LOCK_EX) != 0) die("can't open %s", file);

    /* the number of the event is the number of lines already there, plus one */
    while ((r = read(fd, buf, sizeof buf)) > 0)
        for (ssize_t i = 0; i < r; i++) seq += buf[i] == '\n';
    if (text) {
        mkdirs(path("msg"));
        name = fmt("msg/%ld", seq);
        spit(path(name), text);
    }
    char *line = fmt("%ld %s %s %s %s %s %s\n", seq, now(), from, to, type, arg ? arg : "-", name);
    if (write(fd, line, strlen(line)) != (ssize_t)strlen(line)) die("can't write %s", file);
    close(fd); /* closing releases the lock */
    return seq;
}

/* reads the whole board into *msgs and returns the number of events */
static int board_load(struct msg **msgs) {
    char *text = slurp(path("board"));
    struct msg *m = NULL;
    int n = 0, cap = 0;
    for (char *line = text ? strtok(text, "\n") : NULL; line; line = strtok(NULL, "\n")) {
        if (n == cap && !(m = realloc(m, (cap = cap ? cap * 2 : 64) * sizeof *m))) die("out of memory");
        if (sscanf(line, "%ld %31s %31s %31s %15s %63s %63s", &m[n].seq, m[n].time, m[n].from,
                   m[n].to, m[n].type, m[n].arg, m[n].body) == 7)
            n++;
    }
    *msgs = m;
    return n;
}

static char *body(const struct msg *m) {
    char *text = strcmp(m->body, "-") ? slurp(path(m->body)) : NULL;
    return text ? text : "";
}

/* ================================ Lanes ================================== */

static void check_name(const char *lane) {
    size_t n = strlen(lane);
    if (n == 0 || n > 16 || strspn(lane, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != n)
        die("'%s' is not a lane name: use letters, digits, - and _", lane);
}

/* the pid of the lane's pi, if it is running, else 0 */
static pid_t lane_pid(const char *lane) {
    char *text = slurp(path(fmt("run/%s.pid", lane)));
    pid_t pid = text ? atoi(text) : 0;
    return pid > 0 && kill(pid, 0) == 0 ? pid : 0;
}

static int has_session(const char *lane) {
    glob_t g;
    int found = glob(path(fmt("sessions/*_%s.jsonl", lane)), 0, NULL, &g) == 0 && g.gl_pathc > 0;
    globfree(&g);
    return found;
}

static int not_hidden(const struct dirent *d) {
    return d->d_name[0] != '.';
}

/* the lanes that have a clone, in alphabetical order */
static int lanes(char ***names) {
    struct dirent **list;
    int n = scandir(path("lanes"), &list, not_hidden, alphasort);
    if (n < 0) n = 0;
    *names = malloc((n + 1) * sizeof(char *));
    for (int i = 0; i < n; i++) (*names)[i] = list[i]->d_name;
    return n;
}

static int any_running(void) {
    char **names;
    int n = lanes(&names);
    for (int i = 0; i < n; i++)
        if (lane_pid(names[i])) return 1;
    return 0;
}

/* Commands that change the base or a clone hold this lock: a publish must
 * not run while another one, or the end of a turn, is touching the clones. */
static int Lock = -1;

static void lock(void) {
    mkdirs(Dir);
    Lock = open(path("lock"), O_RDWR | O_CREAT, 0644);
    if (Lock < 0 || flock(Lock, LOCK_EX) != 0) die("can't take %s", path("lock"));
}

static void unlock(void) {
    close(Lock);
    Lock = -1;
}

/* ================================= Base ================================== */

/* the working folder relative to the real tree, or NULL if it lies elsewhere */
static const char *rel_dir(void) {
    size_t n = strlen(Root);
    return strncmp(Dir, Root, n) == 0 && Dir[n] == '/' ? Dir + n + 1 : NULL;
}

/* where the user's repository keeps one of its files, or NULL */
static char *user_path(const char *what) {
    char *out;
    if (git(USER, NULL, &out, "rev-parse", "--git-path", what, NULL) != 0) return NULL;
    chomp(out);
    return out[0] == '/' ? out : fmt("%s/%s", Root, out);
}

/* creates the private repository the first time it is needed */
static void base_init(void) {
    if (exists(path("git/HEAD"))) return;
    gitout(USER, NULL, "init", "-q", "--bare", path("git"), NULL);

    /* files the user already committed are read from the user's repository */
    char *objects = user_path("objects");
    if (objects && exists(objects)) spit(path("git/objects/info/alternates"), fmt("%s\n", objects));

    /* the same ignore rules, plus the working folder: rod adds the master's files there by name */
    char *exclude = user_path("info/exclude"), *rules = exclude ? slurp(exclude) : NULL;
    const char *rel = rel_dir();
    spit(path("git/info/exclude"), fmt("%s\n%s%s%s", rules ? rules : "", rel ? "/" : "", rel ? rel : "",
                                       rel ? "/\n" : ""));

    /* starting from the user's index, git rereads only the files that changed */
    char *index = user_path("index");
    if (index && exists(index)) clonefile(index, path("git/real.index"), 0);
}

/* Records what the master changed in the real tree since the last base
 * commit, as a commit by "master". Returns the head of the base. */
static char *base_record(void) {
    base_init();
    gitout(REAL, NULL, "add", "-A", NULL);
    const char *rel = rel_dir();
    if (rel) {
        char *ex[8];
        for (int i = 0; i < 8; i++) ex[i] = fmt(":(exclude)%s/%s", rel, Own[i]);
        gitout(REAL, NULL, "add", "-A", "-f", "--", rel, ex[0], ex[1], ex[2], ex[3], ex[4], ex[5],
               ex[6], ex[7], NULL);
    }
    char *tree = gitout(REAL, NULL, "write-tree", NULL), *head = ref("refs/heads/base");
    if (head && strcmp(tree, tree_of(head)) == 0) return head;
    head = commit(tree, head, "master", head ? "changes of the master" : "start");
    gitout(HIST, NULL, "update-ref", "refs/heads/base", head, NULL);
    return head;
}

/* ================================ Clones ================================= */

static int is_own(const char *name) {
    for (int i = 0; Own[i]; i++)
        if (strcmp(name, Own[i]) == 0) return 1;
    return 0;
}

/* clones every entry of src into dst, except `skip` and, if own is set, rod's entries */
static void clone_entries(const char *src, const char *dst, const char *skip, int own) {
    DIR *d = opendir(src);
    struct dirent *e;
    if (!d) die("can't read %s", src);
    while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !strcmp(e->d_name, ".git")) continue;
        if ((skip && !strcmp(e->d_name, skip)) || (own && is_own(e->d_name))) continue;
        char *from = fmt("%s/%s", src, e->d_name), *to = fmt("%s/%s", dst, e->d_name);
        if (clonefile(from, to, CLONE_NOFOLLOW) != 0)
            die("can't clone %s: %s (rod needs an APFS disk)", from, strerror(errno));
    }
    closedir(d);
}

/* makes the clone of a new lane from the head of the base */
static void clone_make(const char *lane, const char *head) {
    char *dst = clone_dir(lane);
    const char *rel = rel_dir();
    if (exists(dst)) die("lane %s already exists: a new lane needs a new name", lane);
    mkdirs(path("lanes"));
    gitout(HIST, NULL, "worktree", "add", "-q", "--no-checkout", "--detach", dst, head, NULL);

    /* the real tree without the working folder, then the master's files in it */
    char *top = rel ? strndup(rel, strcspn(rel, "/")) : NULL;
    clone_entries(Root, dst, top, 0);
    if (rel) {
        char *inside = fmt("%s/%s", dst, rel);
        mkdirs(inside);
        clone_entries(Dir, inside, NULL, 1);
    }
    gitout(lane, NULL, "reset", "-q", NULL); /* the clone's index, from its HEAD */
}

/* Records the clone as it is now and returns the tree. It works on a copy of
 * the clone's index, run/<lane>.index, so the lane's own index is untouched. */
static char *clone_tree(const char *lane) {
    char *copy = path(fmt("run/%s.index", lane));
    char *index = gitout(lane, NULL, "rev-parse", "--git-path", "index", NULL);
    if (index[0] != '/') index = fmt("%s/%s", clone_dir(lane), index);
    mkdirs(path("run"));
    unlink(copy);
    if (exists(index) && clonefile(index, copy, 0) != 0) die("can't copy %s", index);
    gitout(lane, copy, "add", "-A", NULL);
    return gitout(lane, copy, "write-tree", NULL);
}

/* Brings a clone up to a new head of the base, merging in the lane's work,
 * and tells the lane `why`, unless it is NULL. Returns 0, or -1 if the lane's
 * work collides with the base: then the clone is left as it was and the
 * master is told. */
static int sync_clone(const char *lane, const char *head, const char *why) {
    for (int attempt = 0; attempt < 3; attempt++) {
        char *was = gitout(lane, NULL, "rev-parse", "HEAD", NULL);
        if (strcmp(was, head) == 0) return 0;
        char *work = clone_tree(lane), *result = tree_of(head), *conflicts, *wip = NULL;
        if (strcmp(work, tree_of(was)) != 0) {
            wip = commit(work, was, fmt("lane %s", lane), "work in progress");
            if (!(result = merge(was, head, wip, &conflicts, NULL))) {
                board_add("rod", "master", "SYNC", lane,
                          fmt("Lane %s's clone was not updated: its work collides with the base in:\n%s",
                              lane, conflicts));
                return -1;
            }
        }
        /* writes the new files; refuses if the lane changed one of them meanwhile */
        if (git(lane, path(fmt("run/%s.index", lane)), NULL, "read-tree", "-m", "-u", work, result, NULL) == 0) {
            gitout(lane, NULL, "reset", "-q", head, NULL);
            /* A stopped lane's last turn is now measured from the new base. Only the
             * turn moves there: what the master changed in the clone after the turn
             * stays outside it, so that publish lists it as the master's. */
            char *last = lane_pid(lane) ? NULL : ref(fmt("refs/lanes/%s", lane));
            if (last) {
                char *turn_tree = merge(was, head, last, &conflicts, NULL);
                gitout(HIST, NULL, "update-ref", fmt("refs/lanes/%s", lane),
                       commit(turn_tree ? turn_tree : result, head, fmt("lane %s", lane),
                              "last turn, on the new base"), NULL);
            }
            if (why)
                board_add("rod", lane, "SYNC", "-",
                          fmt("SYNC\n%s These files changed in your copy:\n%s\n", why, changed(was, head)));
            return 0;
        }
        sleep(1);
    }
    board_add("rod", "master", "SYNC", lane,
              fmt("Lane %s's clone was not updated: the lane kept writing the files involved.", lane));
    return -1;
}

/* brings every clone up to the head of the base, running lanes included */
static void sync_all(const char *head, const char *why) {
    char **names;
    int n = lanes(&names);
    for (int i = 0; i < n; i++)
        if (sync_clone(names[i], head, why) != 0)
            printf("lane %s: clone not updated, see `rod wait`\n", names[i]);
}

/* ================================= Turns ================================= */

/* the file with the lane's first message, for "$BRIEF" */
static char *brief_file(const char *lane) {
    struct msg *m;
    int n = board_load(&m);
    for (int i = 0; i < n; i++)
        if (!strcmp(m[i].type, "BRIEF") && !strcmp(m[i].to, lane)) return path(m[i].body);
    return "";
}

/* Starts one turn of pi in the lane's clone and returns at once. The turn goes
 * on in a process of its own, detached from the caller: the master's shell or
 * tool may stop a long command (Claude Code stops a background command after
 * 30 minutes), and that must not stop the lane. That process, whose pid is in
 * run/<lane>.pid, runs pi for at most PI_LIMIT minutes, then records the clone
 * and writes EXIT on the board with pi's answer. */
static int turn(const char *lane, const char *label, const char *text) {
    char *project = path("project.md"), *log = path(fmt("log/%s.log", lane));
    int limit = getenv("PI_LIMIT") ? atoi(getenv("PI_LIMIT")) : 0, status, limited = 0;
    if (limit <= 0) limit = 45;
    if (!exists(project)) die("%s is missing: the project notes for pi (SKILL.md §1)", project);
    if (!getenv("PI_MODEL") || !*getenv("PI_MODEL")) die("PI_MODEL is not set (see README, installation)");
    mkdirs(path("log"));
    mkdirs(path("sessions"));
    mkdirs(path("run"));

    int fd = open(log, O_RDWR | O_CREAT | O_APPEND, 0644);
    if (fd < 0) die("can't open %s", log);
    dprintf(fd, "=== %s %s ===\n", label, now());
    off_t from = lseek(fd, 0, SEEK_END);
    board_add(lane, "master", "START", "-", NULL);

    pid_t turn_pid = fork();
    if (turn_pid < 0) die("fork: %s", strerror(errno));
    if (turn_pid > 0) {
        spit(path(fmt("run/%s.pid", lane)), fmt("%d\n", turn_pid));
        printf("Lane %s: turn started (%s). `rod wait` reports its end.\n", lane, label);
        return 0;
    }
    /* the turn's own process: a session of its own, rod's errors in the lane's log */
    setsid();
    int null = open("/dev/null", O_RDONLY);
    dup2(null, 0);
    dup2(fd, 1);
    dup2(fd, 2);

    pid_t pid = fork();
    if (pid < 0) die("fork: %s", strerror(errno));
    if (pid == 0) {
        dup2(null, 0);
        dup2(fd, 1);
        dup2(fd, 2);
        if (chdir(clone_dir(lane)) != 0) _exit(127);
        setenv("ROD_LANE", lane, 1);
        setenv("ROD_ROOT", Root, 1);
        setenv("ROD_DIR", Dir, 1);
        setenv("ROD_SKILL", Skill, 1);
        setenv("ASK", fmt("%s/rod/ask", Skill), 1);
        setenv("BRIEF", brief_file(lane), 1);
        setenv("PI_ROD_START", fmt("%ld", (long)time(NULL)), 1);
        setenv("PI_LIMIT", fmt("%d", limit), 1);
        /* pi starts through scripts/rod, which holds pi's arguments */
        char *wrapper = fmt("%s/scripts/rod", Skill);
        execl(wrapper, wrapper, "pi", "--append-system-prompt", project, "-p", "--session-dir",
              path("sessions"), "--session-id", lane, "--", text, (char *)NULL);
        _exit(127);
    }
    /* waits for pi, stopping it at the time limit */
    for (int waited = 0; waitpid(pid, &status, WNOHANG) == 0; waited++) {
        if (waited == limit * 60) {
            dprintf(fd, "=== TIME LIMIT EXCEEDED (%d min): process stopped ===\n", limit);
            kill(pid, SIGTERM);
            limited = 1;
        }
        if (waited == limit * 60 + 30) kill(pid, SIGKILL);
        sleep(1);
    }
    unlink(path(fmt("run/%s.pid", lane)));
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);

    /* pi's answer is what it printed during the turn */
    off_t end = lseek(fd, 0, SEEK_END);
    char *answer = calloc(end - from + 1, 1);
    if (!answer || pread(fd, answer, end - from, from) < 0) die("can't read %s", log);
    dprintf(fd, "=== EXIT %d %s ===\n", code, now());
    close(fd);

    /* what the lane delivered: anything that changes in the clone after this is the master's */
    lock();
    char *head = gitout(lane, NULL, "rev-parse", "HEAD", NULL);
    gitout(HIST, NULL, "update-ref", fmt("refs/lanes/%s", lane),
           commit(clone_tree(lane), head, fmt("lane %s", lane), "last turn"), NULL);
    unlock();
    board_add(lane, "master", "EXIT", limited ? "limit" : fmt("%d", code), answer);
    exit(code);
}

/* =============================== Commands ================================ */

static int cmd_launch(const char *lane, const char *brief, const char *common) {
    check_name(lane);
    if (lane_pid(lane)) die("lane %s is already running", lane);
    if (has_session(lane))
        die("lane %s already has a session: a new lane needs a new name; to continue lane %s use rod send",
            lane, lane);
    char *b = slurp(arg_file(brief)), *c = common ? slurp(arg_file(common)) : "";
    if (!b || !c) die("can't read %s", arg_file(!b ? brief : common));
    char *text = common ? fmt("%s\n\n%s", c, b) : b;

    lock();
    clone_make(lane, base_record());
    unlock();
    long seq = board_add("master", lane, "BRIEF", "-", text);
    mkdirs(path("run"));
    spit(path(fmt("run/%s.cursor", lane)), fmt("%ld\n", seq));
    return turn(lane, "START", text);
}

static int cmd_send(const char *lane, const char *file) {
    char *text = slurp(arg_file(file)), type[16] = "", *arg = "-";
    if (!text) die("can't read %s", arg_file(file));
    if (!exists(clone_dir(lane))) die("lane %s doesn't exist", lane);
    sscanf(text, "%15s", type);

    if (!strcmp(type, "NOTE")) {
        board_add("master", lane, "NOTE", "-", text);
        printf(lane_pid(lane) ? "Lane %s will read it after its next command.\n"
                              : "Lane %s is stopped: it will read it at the first command of its next turn.\n",
               lane);
        return 0;
    }
    if (strcmp(type, "REPLY") && strcmp(type, "CORRECTION") && strcmp(type, "RESUME"))
        die("%s must start with REPLY Hn, CORRECTION, RESUME or NOTE", file);
    if (lane_pid(lane)) die("lane %s is still running: wait for its turn to end", lane);
    if (!has_session(lane)) die("no session for lane %s in %s", lane, path("sessions"));

    /* the turn starts from the base: what was published, and what the master changed, meanwhile */
    lock();
    if (sync_clone(lane, base_record(), "The base changed since your last turn.") != 0)
        printf("Lane %s: its clone stays on its old base, see `rod wait`.\n", lane);
    unlock();

    /* a message can answer several requests: one "REPLY Hn" line each */
    if (!strcmp(type, "REPLY")) {
        arg = "";
        for (char *line = text; line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
            int h;
            if (sscanf(line, "REPLY H%d", &h) == 1) arg = fmt("%s%sH%d", arg, *arg ? "," : "", h);
        }
    }
    board_add("master", lane, type, arg, text);
    return turn(lane, strcmp(arg, "-") ? fmt("%s %s", type, arg) : type, text);
}

static int cmd_ask(void) {
    const char *lane = getenv("ROD_LANE");
    if (!lane) die("rod ask works only inside a lane");
    char *text = read_all(stdin);
    if (text[strspn(text, " \t\r\n")] == '\0') {
        fprintf(stderr, "Empty request: not sent. Run the command again, writing the Step, Question, "
                        "Evidence and Meanwhile lines.\n");
        return 1;
    }
    struct msg *m;
    int n = board_load(&m), h = 1;
    for (int i = 0; i < n; i++) h += !strcmp(m[i].type, "HELP") && !strcmp(m[i].from, lane);
    board_add(lane, "master", "HELP", fmt("H%d", h), fmt("HELP H%d\n%s", h, text));

    printf("Request H%d sent. The reply will arrive as a message starting with: REPLY H%d\n", h, h);
    if (strcasestr(text, "stopping"))
        printf("You wrote STOPPING: make no further attempts on the blocked point. "
               "End the turn with the REPORT (Status: AWAITING REPLY).\n");
    else if (strcasestr(text, "proceeding"))
        printf("Complete the work with the assumption you stated. In the REPORT write "
               "Status: AWAITING REPLY and list the assumption under: Assumptions made.\n");
    else
        printf("If you cannot complete the task without the reply, end the turn with the REPORT. "
               "Otherwise complete the work and list in the REPORT the assumption you carried on with. "
               "In both cases Status: AWAITING REPLY.\n");
    return 0;
}

/* the value of the last "Status:" line of a report */
static char *declared(char *report) {
    char *s = NULL, *p = report;
    while ((p = strstr(p, "Status:")) != NULL) s = p += 7;
    if (!s) return "not written";
    s += strspn(s, " *");
    return strndup(s, strcspn(s, "\n*"));
}

static int cmd_status(void) {
    char **names, *head = ref("refs/heads/base");
    struct msg *m;
    int n = lanes(&names), count = board_load(&m);
    if (n == 0) printf("no lanes\n");
    for (int i = 0; i < n; i++) {
        const char *lane = names[i];
        struct msg *exit = NULL, *start = NULL;
        for (int j = 0; j < count; j++) {
            if (strcmp(m[j].from, lane)) continue;
            if (!strcmp(m[j].type, "EXIT")) exit = &m[j];
            if (!strcmp(m[j].type, "START")) start = &m[j];
        }
        /* a turn whose process died without writing EXIT (killed, machine restarted) */
        int cut = start && (!exit || exit->seq < start->seq);
        char *state = lane_pid(lane)  ? "RUNNING"
                      : cut           ? fmt("interrupted: its turn has no end, see %s", path(fmt("log/%s.log", lane)))
                      : exit          ? fmt("stopped (exit %s)", exit->arg)
                                      : "not started";
        char *at = gitout(lane, NULL, "rev-parse", "HEAD", NULL);
        printf("### %s — %s — report: %s — clone %s\n", lane, state, exit ? declared(body(exit)) : "none",
               head && !strcmp(at, head) ? "on the base" : "behind the base");
        if (exit) printf("  last answer: %s/%s\n", Dir, exit->body);

        /* a request is answered by a later REPLY to the same lane that names it */
        for (int j = 0; j < count; j++) {
            if (strcmp(m[j].from, lane) || strcmp(m[j].type, "HELP")) continue;
            int answered = 0;
            for (int k = j + 1; k < count; k++) {
                if (strcmp(m[k].to, lane) || strcmp(m[k].type, "REPLY")) continue;
                char *list = fmt(",%s,", m[k].arg);
                answered |= strstr(list, fmt(",%s,", m[j].arg)) != NULL;
            }
            if (answered) printf("  %s answered\n", m[j].arg);
            else printf("  %s PENDING: %s/%s\n", m[j].arg, Dir, m[j].body);
        }
    }
    return 0;
}

/* Waits for the next events for the master: help requests, ends of turns,
 * clones that couldn't be updated. Each event is reported once. */
static int cmd_wait(int timeout) {
    char *cursor_file = path("run/master.cursor"), *saved = slurp(cursor_file);
    long cursor = saved ? atol(saved) : 0;
    mkdirs(path("run"));
    for (int t = 0;; t += 2) {
        struct msg *m;
        int n = board_load(&m), found = 0;
        for (int i = 0; i < n; i++) {
            if (m[i].seq <= cursor || strcmp(m[i].to, "master") || !strcmp(m[i].type, "START")) continue;
            printf("%s %s %s %s/%s\n", m[i].type, m[i].from, m[i].arg, Dir, m[i].body);
            found = 1;
        }
        if (found) {
            spit(cursor_file, fmt("%ld\n", m[n - 1].seq));
            break;
        }
        /* lanes launched together with rod wait may still be starting */
        if (t >= 15 && !any_running()) {
            printf("NO LANES RUNNING\n");
            break;
        }
        if (t >= timeout) {
            printf("TIMEOUT %ds\n", timeout);
            break;
        }
        sleep(2);
    }
    printf("\n");
    return cmd_status();
}

static int cmd_diff(const char *lane, int patch) {
    if (!exists(clone_dir(lane))) die("lane %s doesn't exist", lane);
    const char *mode = patch ? "-p" : "--name-status";
    lock();
    char *base = gitout(lane, NULL, "rev-parse", "HEAD", NULL), *now = clone_tree(lane);
    char *last = ref(fmt("refs/lanes/%s", lane));
    unlock();
    if (lane_pid(lane) || !last) {
        printf("== lane %s, work so far\n", lane);
        fflush(stdout);
        git(HIST, NULL, NULL, "--no-pager", "diff", mode, "--no-renames", base, now, NULL);
        return 0;
    }
    printf("== lane %s, its last turn\n", lane);
    fflush(stdout);
    git(HIST, NULL, NULL, "--no-pager", "diff", mode, "--no-renames", base, last, NULL);
    if (strcmp(now, tree_of(last)) != 0) {
        printf("== changed in the clone after the lane's turn\n");
        fflush(stdout);
        git(HIST, NULL, NULL, "--no-pager", "diff", mode, "--no-renames", last, now, NULL);
    }
    return 0;
}

/* the start of the message of a lane's turn that rod moved onto the base
 * with its collisions marked; the files involved follow, one per line */
#define MARKED "last turn, on the new base, with conflict markers in:\n"

/* A publish that collides: the clone moves onto the base, with both versions
 * of each colliding file between conflict markers, and the master settles
 * them there. The turn is recorded with its markers: what the master changes
 * in the clone after that stays the master's. */
static void mark_collision(const char *lane, const char *was, const char *head, const char *last,
                           const char *marked, const char *conflicts) {
    char *now = clone_tree(lane), *in_clone = (char *)marked, *ignored;
    if (strcmp(now, tree_of(last)) != 0) {
        char *edited = commit(now, last, "master", fmt("changes of the master in lane %s's clone", lane));
        char *tree = merge(was, head, edited, &ignored, &in_clone);
        if (tree) in_clone = tree;
    }
    if (git(lane, path(fmt("run/%s.index", lane)), NULL, "read-tree", "-m", "-u", now, in_clone, NULL) != 0)
        die("lane %s's work collides with the base in:\n%sNothing was published.", lane, conflicts);
    gitout(lane, NULL, "reset", "-q", head, NULL);
    gitout(HIST, NULL, "update-ref", fmt("refs/lanes/%s", lane),
           commit(marked, head, fmt("lane %s", lane), fmt(MARKED "%s", conflicts)), NULL);
    die("lane %s's work collides with the base in:\n%sNothing was published. rod brought lane %s's clone "
        "onto the base and wrote both versions into those files, between <<<<<<< (the base's) and "
        ">>>>>>> (the lane's): settle them in the clone, check, and publish again.",
        lane, conflicts, lane);
}

/* Merges a stopped lane's work into the base and the real tree, then brings
 * the lane's clone onto the new base. The other clones move at their next
 * turn, or at `rod sync`. */
static int cmd_publish(const char *lane) {
    char *conflicts, *marked;
    if (!exists(clone_dir(lane))) die("lane %s doesn't exist", lane);
    if (lane_pid(lane)) die("lane %s is still running: wait for its turn to end", lane);
    lock();
    char *last = ref(fmt("refs/lanes/%s", lane));
    if (!last) die("lane %s hasn't finished a turn yet", lane);
    char *head = base_record(), *was = gitout(lane, NULL, "rev-parse", "HEAD", NULL);

    /* after a collision, every file involved must be settled first */
    char *message = gitout(HIST, NULL, "log", "-1", "--format=%B", last, NULL);
    if (!strncmp(message, MARKED, strlen(MARKED)))
        for (char *file = strtok(message + strlen(MARKED), "\n"); file; file = strtok(NULL, "\n")) {
            char *text = slurp(fmt("%s/%s", clone_dir(lane), file));
            if (text && (!strncmp(text, "<<<<<<< ", 8) || strstr(text, "\n<<<<<<< ") || strstr(text, "\n>>>>>>> ")))
                die("%s in lane %s's clone still has conflict markers: nothing was published", file, lane);
        }

    /* the lane's work, merged on top of the base */
    char *tree = merge(was, head, last, &conflicts, &marked);
    if (!tree) mark_collision(lane, was, head, last, marked, conflicts);
    char *top = commit(tree, head, fmt("lane %s", lane), "published");

    /* then what the master changed in the clone after the lane's turn */
    char *now = clone_tree(lane), *mine = "";
    if (strcmp(now, tree_of(last)) != 0) {
        char *edited = commit(now, last, "master", fmt("changes of the master in lane %s's clone", lane));
        if (!(tree = merge(last, top, edited, &conflicts, NULL)))
            die("the master's changes in lane %s's clone collide with the base in:\n%sNothing was published.",
                lane, conflicts);
        mine = changed(last, now);
        top = commit(tree, top, "master", fmt("changes of the master in lane %s's clone", lane));
    }

    /* into the real tree: read-tree refuses to touch a file that changed since base_record */
    if (git(REAL, NULL, NULL, "read-tree", "-m", "-u", head, top, NULL) != 0)
        die("files of the real tree changed while publishing: run rod publish %s again", lane);
    gitout(HIST, NULL, "update-ref", "refs/heads/base", top, NULL);
    gitout(HIST, NULL, "update-ref", fmt("refs/lanes/%s", lane), top, NULL);

    char *files = changed(head, top);
    board_add("rod", "all", "PUBLISH", lane,
              fmt("Lane %s's work entered the base.\n%s\n%s%s", lane, files,
                  *mine ? "Of these, changed by the master after the lane's turn:\n" : "", mine));
    printf("Published lane %s:\n%s\n", lane, files);
    if (*mine) printf("Changed by the master after the lane's turn:\n%s\n", mine);
    if (sync_clone(lane, top, NULL) != 0) printf("lane %s: clone not updated, see `rod wait`\n", lane);
    unlock();
    return 0;
}

/* records the master's changes in the base and brings every clone up to it,
 * running lanes included: with them, what was published since their turn began */
static int cmd_sync(void) {
    lock();
    char *was = ref("refs/heads/base"), *head = base_record();
    if (was && !strcmp(was, head)) printf("The real tree has no new changes.\n");
    else printf("Changes of the master recorded:\n%s\n", was ? changed(was, head) : "(first base)");
    sync_all(head, "The supervisor brought your copy up to the base.");
    unlock();
    return 0;
}

static int cmd_log(void) {
    if (!ref("refs/heads/base")) die("no base yet: it starts with the first rod launch");
    return git(HIST, NULL, NULL, "--no-pager", "log", "--reverse", "--date=format:%H:%M",
               "--format=%n%h %ad %an: %s", "--name-status", "--no-renames", "refs/heads/base", NULL);
}

static int cmd_drop(const char *lane) {
    if (!exists(clone_dir(lane))) die("lane %s doesn't exist", lane);
    if (lane_pid(lane)) die("lane %s is still running", lane);
    lock();
    gitout(HIST, NULL, "worktree", "remove", "--force", clone_dir(lane), NULL);
    git(HIST, NULL, NULL, "update-ref", "-d", fmt("refs/lanes/%s", lane), NULL);
    unlink(path(fmt("run/%s.index", lane)));
    unlock();
    printf("Clone of lane %s deleted.\n", lane);
    return 0;
}

static void usage(void) {
    fprintf(stderr,
            "usage: rod <command>   (relative paths start from the project folder)\n"
            "  launch X <brief> [common]  clone the base, start lane X's first turn\n"
            "  send X <file>              REPLY Hn, CORRECTION, RESUME: resume X; NOTE: tell X now\n"
            "  wait [seconds]             wait for the next events for the master (default 1800)\n"
            "  status                     lanes, reports, help requests\n"
            "  diff X [-p]                lane X's work, then the master's changes in its clone\n"
            "  publish X                  merge X into the base and the real tree\n"
            "  sync                       record the master's changes, bring every clone to the base\n"
            "  log                        the history of the base\n"
            "  drop X                     delete lane X's clone\n"
            "  ask                        (lane only) send a help request, text on stdin\n");
    exit(2);
}

int main(int argc, char **argv) {
    /* run as "$ASK" by a lane, through the link rod/ask */
    const char *cmd = !strcmp(basename(argv[0]), "ask") ? "ask" : argc > 1 ? argv[1] : "";
    char buf[PATH_MAX];

    if (!getenv("ROD_ROOT") || !getenv("ROD_DIR") || !getenv("ROD_SKILL"))
        die("run rod through scripts/rod, which sets its environment");
    Root = strdup(realpath(getenv("ROD_ROOT"), buf) ? buf : getenv("ROD_ROOT"));
    mkdirs(getenv("ROD_DIR"));
    Dir = strdup(realpath(getenv("ROD_DIR"), buf) ? buf : getenv("ROD_DIR"));
    Skill = getenv("ROD_SKILL");

    if (!strcmp(cmd, "ask")) return cmd_ask();
    if (getenv("ROD_LANE")) die("rod %s is for the supervisor, not for a lane", cmd);
    if (argc > 2) check_name(argv[2]);

    if (!strcmp(cmd, "launch") && (argc == 4 || argc == 5)) return cmd_launch(argv[2], argv[3], argv[4]);
    if (!strcmp(cmd, "send") && argc == 4) return cmd_send(argv[2], argv[3]);
    if (!strcmp(cmd, "wait") && argc <= 3) return cmd_wait(argc == 3 ? atoi(argv[2]) : 1800);
    if (!strcmp(cmd, "status") && argc == 2) return cmd_status();
    if (!strcmp(cmd, "diff") && (argc == 3 || (argc == 4 && !strcmp(argv[3], "-p"))))
        return cmd_diff(argv[2], argc == 4);
    if (!strcmp(cmd, "publish") && argc == 3) return cmd_publish(argv[2]);
    if (!strcmp(cmd, "sync") && argc == 2) return cmd_sync();
    if (!strcmp(cmd, "log") && argc == 2) return cmd_log();
    if (!strcmp(cmd, "drop") && argc == 3) return cmd_drop(argv[2]);
    usage();
    return 2;
}
