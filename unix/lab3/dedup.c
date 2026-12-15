#define _XOPEN_SOURCE 700          
#define _DEFAULT_SOURCE            

#include <stdio.h>                 
#include <stdlib.h>                
#include <string.h>                
#include <errno.h>                 
#include <sys/stat.h>              
#include <sys/types.h>             
#include <unistd.h>                
#include <ftw.h>                   
#include <openssl/evp.h>           

typedef struct {                   
    char         *path;            
    unsigned char hash[EVP_MAX_MD_SIZE]; 
    unsigned int  hash_len;        
    off_t         size;            
    dev_t         dev;             
    ino_t         ino;             
} file_entry;                      

static file_entry *g_files    = NULL; 
static size_t      g_nfiles   = 0;    
static size_t      g_capfiles = 0;    

static void add_file(const char *path, const struct stat *st) 
{
    if (g_nfiles == g_capfiles) {  
        g_capfiles = g_capfiles ? g_capfiles * 2 : 64; 
        file_entry *tmp = realloc(g_files, g_capfiles * sizeof(*g_files)); 
        if (!tmp) { perror("realloc"); exit(1); } 
        g_files = tmp;             
    }                              
    file_entry *e = &g_files[g_nfiles++]; 
    e->path = strdup(path);        
    if (!e->path) { perror("strdup"); exit(1); } 
    e->size     = st->st_size;     
    e->dev      = st->st_dev;      
    e->ino      = st->st_ino;      
    e->hash_len = 0;               
}                                  

static int visit(const char *path, const struct stat *st, int flag, struct FTW *ftw) 
{
    (void)ftw;                     
    if (flag == FTW_F && S_ISREG(st->st_mode)) 
        add_file(path, st);        
    return 0;                      
}                                  

static int compute_sha1(const char *path, unsigned char *out, unsigned int *out_len) 
{
    FILE *f = fopen(path, "rb");   
    if (!f) return -1;             

    EVP_MD_CTX *ctx = EVP_MD_CTX_new(); 
    if (!ctx) { fclose(f); return -1; } 

    int rc = -1;                   
    if (EVP_DigestInit_ex(ctx, EVP_sha1(), NULL) == 1) { 
        unsigned char buf[1 << 16]; 
        size_t n;                  
        rc = 0;                    
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) { 
            if (EVP_DigestUpdate(ctx, buf, n) != 1) { rc = -1; break; } 
        }                          
        if (rc == 0 && ferror(f)) rc = -1; 
        if (rc == 0 && EVP_DigestFinal_ex(ctx, out, out_len) != 1) rc = -1; 
    }                              
    EVP_MD_CTX_free(ctx);          
    fclose(f);                     
    return rc;                     
}                                  

static int cmp_entries(const void *a, const void *b) 
{
    const file_entry *x = a, *y = b; 
    if (x->dev  != y->dev)  return (x->dev  < y->dev)  ? -1 : 1; 
    if (x->size != y->size) return (x->size < y->size) ? -1 : 1; 
    if (x->hash_len != y->hash_len) 
        return (x->hash_len < y->hash_len) ? -1 : 1; 
    return memcmp(x->hash, y->hash, x->hash_len); 
}                                  

static int replace_with_hardlink(const char *keep, const char *dup) 
{
    size_t len = strlen(dup) + 32; 
    char *tmp = malloc(len);       
    if (!tmp) return -1;           
    snprintf(tmp, len, "%s.dedup.%ld", dup, (long)getpid()); 
    unlink(tmp);                   

    int rc = -1, saved = 0;        
    if (link(keep, tmp) == 0) {    
        if (rename(tmp, dup) == 0) { 
            rc = 0;                
        } else {                   
            saved = errno;         
            unlink(tmp);           
            errno = saved;         
        }                          
    }                              
    free(tmp);                     
    return rc;                     
}                                  

int main(int argc, char **argv)    
{
    if (argc != 2) {               
        fprintf(stderr, "Usage: %s <directory>\n", argv[0]); 
        return 1;                  
    }                              
    struct stat st;                
    if (stat(argv[1], &st) != 0 || !S_ISDIR(st.st_mode)) { 
        fprintf(stderr, "Not a directory: %s\n", argv[1]); 
        return 1;                  
    }                              

    if (nftw(argv[1], visit, 20, FTW_PHYS) != 0) 
        perror("nftw");            

    fprintf(stderr, "Found %zu regular files\n", g_nfiles); 

    for (size_t i = 0; i < g_nfiles; i++) { 
        if (compute_sha1(g_files[i].path, g_files[i].hash, 
                         &g_files[i].hash_len) != 0) { 
            fprintf(stderr, "hash failed: %s (%s)\n", 
                    g_files[i].path, strerror(errno)); 
            g_files[i].hash_len = 0; 
        }                          
    }                              

    qsort(g_files, g_nfiles, sizeof(*g_files), cmp_entries); 

    size_t i = 0;                  
    while (i < g_nfiles) {         
        size_t j = i + 1;          
        while (j < g_nfiles          
               && g_files[j].dev      == g_files[i].dev 
               && g_files[j].size     == g_files[i].size 
               && g_files[j].hash_len == g_files[i].hash_len 
               && memcmp(g_files[j].hash, g_files[i].hash, 
                         g_files[i].hash_len) == 0) 
            j++;                   

        if (j - i > 1 && g_files[i].hash_len > 0) { 
            const char *keep = g_files[i].path; 
            dev_t kdev = g_files[i].dev; 
            ino_t kino = g_files[i].ino; 

            fprintf(stderr, "Duplicates (%zu): keep %s\n", j - i, keep); 
            for (size_t k = i + 1; k < j; k++) { 
                if (g_files[k].dev == kdev && g_files[k].ino == kino) { 
                    fprintf(stderr, "  %s already linked\n", g_files[k].path); 
                    continue;      
                }                  
                fprintf(stderr, "  -> link %s\n", g_files[k].path); 
                if (replace_with_hardlink(keep, g_files[k].path) != 0) 
                    fprintf(stderr, "     FAILED: %s\n", strerror(errno)); 
            }                      
        }                          
        i = j;                     
    }                              

    for (size_t k = 0; k < g_nfiles; k++) free(g_files[k].path); 
    free(g_files);                 
    return 0;                      
}                                  