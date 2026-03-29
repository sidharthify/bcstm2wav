/*
 * bcstm2wav.c
 * bcstm2wav, C/Linux port of the original C# CLI tool by HouseBreaker.
 * Wraps vgmstream-cli to batch-convert Nintendo 3DS .bcstm audio files to WAV.
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>
#include <unistd.h>
#include <libgen.h>
#include <limits.h>
#include <pthread.h>

/* ------------------------------------------------------------------ */
/* ANSI colour helpers                                                  */
/* ------------------------------------------------------------------ */
#define ANSI_RED    "\033[31m"
#define ANSI_GREEN  "\033[32m"
#define ANSI_RESET  "\033[0m"

static void log_error(const char *msg)
{
    fprintf(stderr, ANSI_RED "Error: %s" ANSI_RESET "\n", msg);
}

/* ------------------------------------------------------------------ */
/* Dynamic string array                                                 */
/* ------------------------------------------------------------------ */
typedef struct {
    char  **data;
    size_t  len;
    size_t  cap;
} StringVec;

static void sv_init(StringVec *v)
{
    v->data = NULL;
    v->len  = 0;
    v->cap  = 0;
}

static void sv_push(StringVec *v, const char *s)
{
    if (v->len == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 16;
        v->data = realloc(v->data, v->cap * sizeof(char *));
        if (!v->data) { perror("realloc"); exit(EXIT_FAILURE); }
    }
    v->data[v->len++] = strdup(s);
}

static void sv_free(StringVec *v)
{
    for (size_t i = 0; i < v->len; i++) free(v->data[i]);
    free(v->data);
    v->data = NULL;
    v->len = v->cap = 0;
}

/* ------------------------------------------------------------------ */
/* vgmstream-cli location                                               */
/* ------------------------------------------------------------------ */

/*
 * Try to find the vgmstream-cli binary.
 */
static char g_vgmstream[PATH_MAX] = {0};

static int find_vgmstream(void)
{
    /* Alongside executable */
    char exe_path[PATH_MAX] = {0};
    ssize_t n = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
    if (n > 0) {
        exe_path[n] = '\0';
        char *dir = dirname(exe_path);
        snprintf(g_vgmstream, sizeof(g_vgmstream),
                 "%s/VGMStream/vgmstream-cli", dir);
        if (access(g_vgmstream, X_OK) == 0)
            return 1;
    }

    /* Rely on PATH */
    snprintf(g_vgmstream, sizeof(g_vgmstream), "vgmstream-cli");
    return 1;
}

/* ------------------------------------------------------------------ */
/* Directory / path helpers                                             */
/* ------------------------------------------------------------------ */

static int is_directory(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    return S_ISDIR(st.st_mode);
}

static int path_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

/* Ensure a directory exists, creating it if needed. */
static void mkdir_p(const char *path)
{
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s", path);
    size_t len = strlen(tmp);
    if (len && tmp[len - 1] == '/') tmp[--len] = '\0';

    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
}

/* Collect all .bcstm files in a directory */
static void find_bcstm_files(const char *dir_path, StringVec *out)
{
    DIR *d = opendir(dir_path);
    if (!d) {
        char msg[PATH_MAX + 64];
        snprintf(msg, sizeof(msg), "Cannot open directory \"%s\": %s",
                 dir_path, strerror(errno));
        log_error(msg);
        return;
    }

    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
        const char *name = entry->d_name;
        size_t nlen = strlen(name);
        if (nlen > 6 && strcasecmp(name + nlen - 6, ".bcstm") == 0) {
            char full[PATH_MAX];
            snprintf(full, sizeof(full), "%s/%s", dir_path, name);
            sv_push(out, full);
        }
    }
    closedir(d);
}

/* Return the filename without extension. */
static char *stem(const char *path)
{
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    char *s = strdup(base);
    char *dot = strrchr(s, '.');
    if (dot) *dot = '\0';
    return s;
}

/* ------------------------------------------------------------------ */
/* Single file conversion                                               */
/* ------------------------------------------------------------------ */

static void convert_one(const char *input_path, const char *output_dir)
{
    /* Build output wav path: <output_dir>/<stem>.wav */
    char *s = stem(input_path);
    char out_wav[PATH_MAX];
    snprintf(out_wav, sizeof(out_wav), "%s/%s.wav", output_dir, s);
    free(s);

    /*
     * Invoke: vgmstream-cli -o <out_wav> <input_path>
     * -i flag: ignore looping, play once (clean WAV output)
     */
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return;
    }

    if (pid == 0) {
        /* Child process */
        char *argv[] = {
            g_vgmstream,
            "-i",
            "-o", out_wav,
            (char *)input_path,
            NULL
        };
        execvp(g_vgmstream, argv);
        /* If we get here, exec failed */
        fprintf(stderr, ANSI_RED
                "Error: could not execute \"%s\": %s\n"
                "Install vgmstream-cli: sudo apt install vgmstream-tools\n"
                ANSI_RESET,
                g_vgmstream, strerror(errno));
        _exit(EXIT_FAILURE);
    }

    int status;
    waitpid(pid, &status, 0);

    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        const char *base = strrchr(input_path, '/');
        base = base ? base + 1 : input_path;
        printf(ANSI_GREEN "%s converted successfully\n" ANSI_RESET, base);
    }
    /* vgmstream-cli prints its own error messages on failure */
}

/* ------------------------------------------------------------------ */
/* Parallel conversion (pthreads)                                       */
/* ------------------------------------------------------------------ */

typedef struct {
    const char *input_path;
    const char *output_dir;
} ConvertJob;

static void *convert_thread(void *arg)
{
    ConvertJob *job = (ConvertJob *)arg;
    convert_one(job->input_path, job->output_dir);
    return NULL;
}

static void convert_parallel(StringVec *files, const char *output_dir)
{
    size_t n = files->len;
    pthread_t *threads = malloc(n * sizeof(pthread_t));
    ConvertJob *jobs    = malloc(n * sizeof(ConvertJob));
    if (!threads || !jobs) { perror("malloc"); exit(EXIT_FAILURE); }

    for (size_t i = 0; i < n; i++) {
        jobs[i].input_path = files->data[i];
        jobs[i].output_dir = output_dir;
        if (pthread_create(&threads[i], NULL, convert_thread, &jobs[i]) != 0) {
            perror("pthread_create");
            /* Fall back: run synchronously */
            convert_one(files->data[i], output_dir);
            threads[i] = 0;
        }
    }

    for (size_t i = 0; i < n; i++) {
        if (threads[i]) pthread_join(threads[i], NULL);
    }

    free(threads);
    free(jobs);
}

/* ------------------------------------------------------------------ */
/* Argument parsing                                                     */
/* ------------------------------------------------------------------ */

static void print_usage(const char *prog)
{
    printf("BCSTM to WAV Converter\n");
    printf("Usage: %s <file|dir> [<file|dir> ...] [-o <output_dir>]\n", prog);
    printf("\n");
    printf("  Converts Nintendo 3DS .bcstm audio files to WAV using vgmstream-cli.\n");
    printf("  If a directory is given, all .bcstm files in it are converted.\n");
    printf("\n");
    printf("  -o <output_dir>   Write output files here (default: <input_dir>/converted/)\n");
    printf("\n");
    printf("Dependencies:\n");
    printf("  vgmstream-cli — install with: sudo apt install vgmstream-tools\n");
}

/* ------------------------------------------------------------------ */
/* Main!                                                                */
/* ------------------------------------------------------------------ */

int main(int argc, char *argv[])
{
    if (argc < 2) {
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }

    find_vgmstream();

    char *output_dir_arg = NULL;
    int input_count = argc - 1;

    if (argc >= 4 && strcmp(argv[argc - 2], "-o") == 0) {
        output_dir_arg = argv[argc - 1];
        input_count    = argc - 3;
    } else if (argc >= 3 && strcmp(argv[argc - 2], "-o") == 0) {
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }

    if (input_count <= 0) {
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }

    /* Process each input path */
    for (int i = 1; i <= input_count; i++) {
        const char *input_path = argv[i];

        if (!path_exists(input_path)) {
            char msg[PATH_MAX + 64];
            snprintf(msg, sizeof(msg), "File or folder \"%s\" not found!", input_path);
            log_error(msg);
            continue;
        }

        /* Determine output directory */
        char output_dir[PATH_MAX];
        if (output_dir_arg) {
            snprintf(output_dir, sizeof(output_dir), "%s", output_dir_arg);
        } else {
            /* Default: <input_dir>/converted/ */
            if (is_directory(input_path)) {
                snprintf(output_dir, sizeof(output_dir), "%s/converted", input_path);
            } else {
                char tmp[PATH_MAX];
                snprintf(tmp, sizeof(tmp), "%s", input_path);
                char *dir = dirname(tmp);
                snprintf(output_dir, sizeof(output_dir), "%s/converted", dir);
            }
        }
        mkdir_p(output_dir);

        printf("Output directory: %s\n", output_dir);

        if (is_directory(input_path)) {
            StringVec files;
            sv_init(&files);
            find_bcstm_files(input_path, &files);

            if (files.len == 0) {
                printf("No .bcstm files found in \"%s\"\n", input_path);
            } else {
                printf("Files to convert: %zu\n", files.len);
                convert_parallel(&files, output_dir);
            }
            sv_free(&files);
        } else {
            convert_one(input_path, output_dir);
        }
    }

    printf(ANSI_GREEN "Finished!\n" ANSI_RESET);
    return EXIT_SUCCESS;
}
