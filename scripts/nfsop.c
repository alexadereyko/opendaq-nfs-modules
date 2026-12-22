// A user-space NFSv3 client for probes that must not touch the kernel client.
// nfsop <port> < commands; one command per line: ls|cat|head|ln|mkdir|rmdir|rm|write <args>
#include <stdint.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <nfsc/libnfs.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char** argv)
{
    char url[128];
    snprintf(url, sizeof url, "nfs://127.0.0.1/?version=3&nfsport=%s&mountport=%s", argv[1], argv[1]);
    struct nfs_context* nfs = nfs_init_context();
    struct nfs_url* u = nfs_parse_url_dir(nfs, url);
    if (!u || nfs_mount(nfs, u->server, u->path))
    {
        fprintf(stderr, "mount: %s\n", nfs_get_error(nfs));
        return 1;
    }
    char line[4096];
    while (fgets(line, sizeof line, stdin))
    {
        line[strcspn(line, "\n")] = 0;
        if (!*line)
            continue;
        if (*line == '#')
        {
            printf("%s\n", line);
            continue;
        }
        char cmd[16] = "", a[2048] = "", b[2048] = "";
        sscanf(line, "%15s %2047s %2046[^\n]", cmd, a, b);
        double s = now();
        int rc = 0;
        if (!strcmp(cmd, "ls"))
        {
            struct nfsdir* d;
            if (!(rc = nfs_opendir(nfs, a, &d)))
            {
                struct nfsdirent* e;
                int n = 0;
                printf("  ");
                while ((e = nfs_readdir(nfs, d)))
                    if (strcmp(e->name, ".") && strcmp(e->name, ".."))
                    {
                        printf("%s%s ", e->name, S_ISDIR(e->mode) ? "/" : S_ISLNK(e->mode) ? "@" : "");
                        n++;
                    }
                printf("(%d)\n", n);
                nfs_closedir(nfs, d);
            }
        }
        else if (!strcmp(cmd, "cat") || !strcmp(cmd, "head"))
        {
            struct nfsfh* f;
            if (!(rc = nfs_open(nfs, a, O_RDONLY, &f)))
            {
                char buf[512];
                int n = nfs_read(nfs, f, sizeof buf - 1, buf);
                if (n >= 0)
                {
                    buf[n] = 0;
                    if (!strcmp(cmd, "head"))
                    {
                        char* p = strchr(buf, '\n');
                        if (p)
                            p = strchr(p + 1, '\n');
                        if (p)
                            *p = 0;
                    }
                    printf("  %s\n", buf);
                }
                else
                    rc = n;
                nfs_close(nfs, f);
            }
        }
        else if (!strcmp(cmd, "write"))
        {
            struct nfsfh* f;
            if (!(rc = nfs_open(nfs, a, O_WRONLY, &f)))
            {
                strcat(b, "\n");
                int n = nfs_write(nfs, f, strlen(b), b);
                if (n < 0)
                    rc = n;
                nfs_close(nfs, f);
            }
        }
        else if (!strcmp(cmd, "ln"))
            rc = nfs_symlink(nfs, a, b);
        else if (!strcmp(cmd, "mkdir"))
            rc = nfs_mkdir(nfs, a);
        else if (!strcmp(cmd, "rmdir"))
            rc = nfs_rmdir(nfs, a);
        else if (!strcmp(cmd, "rm"))
            rc = nfs_unlink(nfs, a);
        else
        {
            printf("unknown %s\n", cmd);
            continue;
        }
        printf("%-70.70s %s %.2fs%s%s\n", line, rc ? "ERR" : "ok ", now() - s, rc ? "  " : "", rc ? nfs_get_error(nfs) : "");
        fflush(stdout);
    }
    nfs_destroy_url(u);
    nfs_destroy_context(nfs);
    return 0;
}
