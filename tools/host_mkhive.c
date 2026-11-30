#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apex_cmlib.h"

#define MAX_INF_SIZE   65536U
#define MAX_HIVE_SIZE  131072U

static void print_usage(const char *prog) {
    fprintf(stderr, "Usage: %s <input.inf> <output.hiv> [--verify]\n", prog);
}

int main(int argc, char **argv) {
    if (argc < 3 || argc > 4) {
        print_usage(argv[0]);
        return 1;
    }

    const char *inf_path = argv[1];
    const char *out_path = argv[2];
    int do_verify = (argc == 4 && strcmp(argv[3], "--verify") == 0);

    FILE *fin = fopen(inf_path, "rb");
    if (!fin) {
        fprintf(stderr, "host_mkhive: failed to open '%s'\n", inf_path);
        return 1;
    }

    char *inf_buf = (char *)malloc(MAX_INF_SIZE);
    if (!inf_buf) {
        fclose(fin);
        return 1;
    }

    size_t inf_len = fread(inf_buf, 1, MAX_INF_SIZE - 1U, fin);
    fclose(fin);
    inf_buf[inf_len] = '\0';

    CMLIB_BUILDER *builder = (CMLIB_BUILDER *)malloc(sizeof(CMLIB_BUILDER));
    uint8_t *hive_buf = (uint8_t *)malloc(MAX_HIVE_SIZE);
    if (!builder || !hive_buf) {
        free(inf_buf);
        free(builder);
        free(hive_buf);
        return 1;
    }

    NTSTATUS st = CmlibParseInfManifest(builder, inf_buf, (SIZE_T)inf_len);
    if (!NT_SUCCESS(st)) {
        fprintf(stderr, "host_mkhive: parse error (NTSTATUS=0x%08X)\n", (unsigned)st);
        free(inf_buf);
        free(builder);
        free(hive_buf);
        return 1;
    }

    SIZE_T hive_size = 0;
    st = CmlibBuilderFinalize(builder, hive_buf, MAX_HIVE_SIZE, &hive_size);
    if (!NT_SUCCESS(st)) {
        fprintf(stderr, "host_mkhive: finalize error (NTSTATUS=0x%08X)\n", (unsigned)st);
        free(inf_buf);
        free(builder);
        free(hive_buf);
        return 1;
    }

    /* Self-validate using the exact same routine executed by ntoskrnl */
    st = CmlibValidateHive(hive_buf, hive_size);
    if (!NT_SUCCESS(st)) {
        fprintf(stderr, "host_mkhive: self-validation failed (NTSTATUS=0x%08X)\n", (unsigned)st);
        free(inf_buf);
        free(builder);
        free(hive_buf);
        return 1;
    }

    FILE *fout = fopen(out_path, "wb");
    if (!fout) {
        fprintf(stderr, "host_mkhive: failed to write '%s'\n", out_path);
        free(inf_buf);
        free(builder);
        free(hive_buf);
        return 1;
    }
    if (fwrite(hive_buf, 1, (size_t)hive_size, fout) != (size_t)hive_size) {
        fprintf(stderr, "host_mkhive: short write to '%s'\n", out_path);
        fclose(fout);
        free(inf_buf);
        free(builder);
        free(hive_buf);
        return 1;
    }
    fclose(fout);

    if (do_verify) {
        const CM_HIVE_HEADER *hdr = (const CM_HIVE_HEADER *)hive_buf;
        printf("[HOST_MKHIVE] Verified APXH v%u: %u keys, %u values, %u bytes, checksum=0x%08X\n",
               hdr->Version, hdr->KeyCount, hdr->ValueCount, hdr->TotalSize, hdr->CheckSum);
    }

    free(inf_buf);
    free(builder);
    free(hive_buf);
    return 0;
}
