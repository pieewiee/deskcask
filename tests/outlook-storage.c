/* Compile the patched lookup functions with a directory reader that can fail
 * without touching the result buffer. No Outlook profile or files required. */
#include <assert.h>
#include <stdint.h>
#include <string.h>

typedef int32_t HRESULT, LONG;
typedef uint32_t DirRef, ULONG;
typedef char OLECHAR;
#define DIRENTRY_NULL UINT32_MAX
#define DIRENTRY_RELATION_DIR 0
#define DIRENTRY_RELATION_PREVIOUS 1
#define DIRENTRY_RELATION_NEXT 2
#define FAILED(hr) ((hr) < 0)
#define S_OK 0
#define STG_E_READFAULT ((HRESULT)0x8003001e)
#define STG_E_FILENOTFOUND ((HRESULT)0x80030002)
typedef struct {
    const char *name;
    DirRef dirRootEntry, leftChild, rightChild;
} DirEntry;
typedef struct { DirRef fail; unsigned reads; } StorageBaseImpl;

static HRESULT StorageBaseImpl_ReadDirEntry(StorageBaseImpl *storage, DirRef index, DirEntry *data)
{
    static const DirEntry entries[] = {
        {"root", 1, DIRENTRY_NULL, DIRENTRY_NULL},
        {"B", DIRENTRY_NULL, 2, DIRENTRY_NULL},
        {"A", DIRENTRY_NULL, DIRENTRY_NULL, DIRENTRY_NULL}
    };
    assert(++storage->reads <= 3 && index < 3);
    if (index == storage->fail) return STG_E_READFAULT;
    *data = entries[index];
    return S_OK;
}

#define entryNameCmp strcmp
#include "storage-lookup.inc"

int main(void)
{
    DirEntry data;
    DirRef ref;
    ULONG relation;
    StorageBaseImpl storage;
    for (DirRef fail = 0; fail <= 2; fail++) {
        storage = (StorageBaseImpl){fail, 0};
        assert(findElement(&storage, 0, "A", &data, &ref) == STG_E_READFAULT);
        assert(storage.reads == fail + 1 && ref == DIRENTRY_NULL);
        storage.reads = 0;
        assert(findTreeParent(&storage, 0, "A", &data, &ref, &relation) == STG_E_READFAULT);
        assert(storage.reads == fail + 1);
    }
    storage = (StorageBaseImpl){DIRENTRY_NULL, 0};
    assert(findElement(&storage, 0, "A", &data, &ref) == S_OK && ref == 2);
    storage.reads = 0;
    assert(findElement(&storage, 0, "C", &data, &ref) == S_OK && ref == DIRENTRY_NULL);
    storage.reads = 0;
    assert(findTreeParent(&storage, 0, "A", &data, &ref, &relation) == S_OK);
    assert(ref == 1 && relation == DIRENTRY_RELATION_PREVIOUS);
    return 0;
}
