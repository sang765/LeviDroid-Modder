#!/usr/bin/env python3
"""Regenerate app/src/main/jniLibs/arm64-v8a/libdiscord_partner_sdk.so as a
no-op stub.

LeviDroid-Modder ships upstream's libgxcore.so, whose Android build is linked
against the Discord Partner SDK (DT_NEEDED libdiscord_partner_sdk.so). The
real SDK AAR is a private LeviMC artifact, and this fork implements Discord
RPC in Java (core/discord/DiscordGateway.kt), so the native SDK surface is
never called -- it only has to resolve at load time, because libgxcore.so
links with BIND_NOW.

Usage:
  sudo apt-get install -y binutils gcc-aarch64-linux-gnu
  git show upstream/main:app/src/main/jniLibs/arm64-v8a/libgxcore.so > /tmp/gx.so
  readelf -sW /tmp/gx.so | awk '$7=="UND"{print $8}' | sort -u \
      | grep '^Discord_' > /tmp/discord_syms.txt
  python3 scripts/make_discord_stub.py /tmp/discord_syms.txt \
      app/src/main/jniLibs/arm64-v8a/libdiscord_partner_sdk.so

The stub exports every requested Discord_* symbol as a function returning 0.
It also provides __emutls_get_address, which the real SDK exports and
libgxcore.so imports for its emulated TLS state; without it gxcore fails to
load with "cannot locate symbol __emutls_get_address". Compiled -nostdlib so
it carries no host-libc dependency and resolves the pthread/memory calls
against the Android libc already loaded in the process. Linked with -z now
like the real SDK so those calls bind before libMallocRedirect joins the
lookup group.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

EMUTLS_SOURCE = r"""
typedef unsigned long emutls_size_t;
typedef unsigned long emutls_uintptr_t;
typedef int emutls_key_t;
typedef int emutls_once_t;
typedef struct { int __private[10]; } emutls_mutex_t;

typedef struct {
  emutls_uintptr_t skip_destructor_rounds;
  emutls_uintptr_t size;
  void *data[];
} emutls_address_array;

typedef struct {
  emutls_uintptr_t size;
  emutls_uintptr_t align;
  union {
    emutls_uintptr_t index;
    void *address;
  } object;
  void *value;
} emutls_control;

extern void *malloc(emutls_size_t);
extern void *realloc(void *, emutls_size_t);
extern void free(void *);
extern void abort(void);
extern void *memcpy(void *, const void *, emutls_size_t);
extern void *memset(void *, int, emutls_size_t);
extern int pthread_once(emutls_once_t *, void (*)(void));
extern int pthread_key_create(emutls_key_t *, void (*)(void *));
extern void *pthread_getspecific(emutls_key_t);
extern int pthread_setspecific(emutls_key_t, const void *);
extern int pthread_mutex_lock(emutls_mutex_t *);
extern int pthread_mutex_unlock(emutls_mutex_t *);

static emutls_mutex_t emutls_mutex = {0};
static emutls_key_t emutls_pthread_key = 0;
static emutls_once_t emutls_once = 0;
static emutls_uintptr_t emutls_num_object = 0;

static void *emutls_alloc_aligned(emutls_uintptr_t align, emutls_size_t size) {
  if (align < sizeof(void *)) align = sizeof(void *);
  if ((align & (align - 1)) != 0) abort();
  emutls_uintptr_t extra = align - 1 + sizeof(void *);
  char *object = (char *)malloc(extra + size);
  if (object == 0) abort();
  void *base = (void *)(((emutls_uintptr_t)(object + extra)) & ~(emutls_uintptr_t)(align - 1));
  ((void **)base)[-1] = object;
  return base;
}

static void emutls_free_aligned(void *base) {
  if (base != 0) free(((void **)base)[-1]);
}

static void emutls_key_destructor(void *ptr) {
  emutls_address_array *array = (emutls_address_array *)ptr;
  if (array->skip_destructor_rounds > 0) {
    array->skip_destructor_rounds--;
    pthread_setspecific(emutls_pthread_key, array);
  } else {
    for (emutls_uintptr_t i = 0; i < array->size; ++i) {
      if (array->data[i] != 0) emutls_free_aligned(array->data[i]);
    }
    free(ptr);
  }
}

static void emutls_init_func(void) {
  if (pthread_key_create(&emutls_pthread_key, emutls_key_destructor) != 0) abort();
}

static void emutls_init_once(void) {
  pthread_once(&emutls_once, emutls_init_func);
}

static emutls_uintptr_t emutls_get_index(emutls_control *control) {
  emutls_uintptr_t index = __atomic_load_n(&control->object.index, __ATOMIC_ACQUIRE);
  if (index == 0) {
    emutls_init_once();
    pthread_mutex_lock(&emutls_mutex);
    index = control->object.index;
    if (index == 0) {
      index = ++emutls_num_object;
      __atomic_store_n(&control->object.index, index, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&emutls_mutex);
  }
  return index;
}

static emutls_uintptr_t emutls_new_data_array_size(emutls_uintptr_t index) {
  emutls_uintptr_t header_words = sizeof(emutls_address_array) / sizeof(void *);
  return ((index + header_words + 15) & ~(emutls_uintptr_t)15) - header_words;
}

static emutls_size_t emutls_asize(emutls_uintptr_t n) {
  return n * sizeof(void *) + sizeof(emutls_address_array);
}

static emutls_address_array *emutls_get_address_array(emutls_uintptr_t index) {
  emutls_address_array *array = (emutls_address_array *)pthread_getspecific(emutls_pthread_key);
  if (array == 0) {
    emutls_uintptr_t new_size = emutls_new_data_array_size(index);
    array = (emutls_address_array *)malloc(emutls_asize(new_size));
    if (array == 0) abort();
    memset(array->data, 0, new_size * sizeof(void *));
    array->skip_destructor_rounds = 1;
    array->size = new_size;
    pthread_setspecific(emutls_pthread_key, array);
  } else if (index > array->size) {
    emutls_uintptr_t orig_size = array->size;
    emutls_uintptr_t new_size = emutls_new_data_array_size(index);
    array = (emutls_address_array *)realloc(array, emutls_asize(new_size));
    if (array == 0) abort();
    memset(array->data + orig_size, 0, (new_size - orig_size) * sizeof(void *));
    array->size = new_size;
    pthread_setspecific(emutls_pthread_key, array);
  }
  return array;
}

static void *emutls_allocate_object(emutls_control *control) {
  emutls_size_t size = control->size;
  emutls_uintptr_t align = control->align;
  void *base = emutls_alloc_aligned(align, size);
  if (control->value != 0) memcpy(base, control->value, size);
  else memset(base, 0, size);
  return base;
}

__attribute__((visibility("default"), weak)) void *__emutls_get_address(emutls_control *control) {
  emutls_uintptr_t index = emutls_get_index(control);
  emutls_address_array *array = emutls_get_address_array(index--);
  if (array->data[index] == 0) array->data[index] = emutls_allocate_object(control);
  return array->data[index];
}
"""


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    syms_file, out_path = Path(sys.argv[1]), Path(sys.argv[2])
    syms = [s.strip() for s in syms_file.read_text().splitlines() if s.strip()]
    if not syms:
        raise SystemExit(f"no symbols listed in {syms_file}")
    with tempfile.NamedTemporaryFile("w", suffix=".c", delete=False) as c:
        c.write("/* Generated by scripts/make_discord_stub.py -- do not edit. */\n")
        c.write("/* No-op Discord Partner SDK surface: resolves load-time symbols only. */\n")
        c.write(EMUTLS_SOURCE)
        for s in syms:
            c.write(f"long {s}(void) {{ return 0; }}\n")
        source = c.name
    subprocess.run(
        ["aarch64-linux-gnu-gcc", "-nostdlib", "-shared", "-fPIC", "-O2",
         "-fno-stack-protector", "-Wl,-soname,libdiscord_partner_sdk.so",
         "-Wl,--build-id=none", "-Wl,-z,now", "-o", str(out_path), source],
        check=True,
    )
    print(f"wrote {out_path} with {len(syms)} stub symbols")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
