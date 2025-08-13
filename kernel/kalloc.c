// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel.
                   // defined by kernel.ld.

struct run {
  struct run *next;
};

struct {
  struct spinlock lock;
  struct run *freelist;
} kmem;

// reference counts for physical pages
static int refcnt[(PHYSTOP) / PGSIZE];

static inline int
pa2idx(uint64 pa){
  return pa / PGSIZE;
}

int
get_refcnt(uint64 pa){
  int idx = pa2idx(pa);
  if(idx < 0 || idx >= (PHYSTOP/PGSIZE)) return 0;
  return refcnt[idx];
}

void
incref(uint64 pa){
  acquire(&kmem.lock);
  refcnt[pa2idx(pa)]++;
  release(&kmem.lock);
}

void
decref(uint64 pa){
  acquire(&kmem.lock);
  int *c = &refcnt[pa2idx(pa)];
  (*c)--;
  int v = *c;
  release(&kmem.lock);
  if(v == 0){
    kfree((void*)pa);
  }
}

void
kinit()
{
  initlock(&kmem.lock, "kmem");
  freerange(end, (void*)PHYSTOP);
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE){
    // initialize refcount to 1 then immediately free (kfree won't re-free)
    // We directly push to freelist so set refcnt 1 then kfree sets pattern.
    kfree(p);
  }
}

// Free the page of physical memory pointed at by pa,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
void
kfree(void *pa)
{
  struct run *r;

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");

  int idx = pa2idx((uint64)pa);
  acquire(&kmem.lock);
  if(refcnt[idx] != 0){
    refcnt[idx] = 0;
  }
  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);  
  r = (struct run*)pa;
  r->next = kmem.freelist;
  kmem.freelist = r;
  release(&kmem.lock);
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r;

  acquire(&kmem.lock);
  r = kmem.freelist;
  if(r)
    kmem.freelist = r->next;
  release(&kmem.lock);

  if(r)
    memset((char*)r, 5, PGSIZE); // fill with junk
  if(r){
    acquire(&kmem.lock);
    refcnt[pa2idx((uint64)r)] = 1;
    release(&kmem.lock);
  }
  return (void*)r;
}
