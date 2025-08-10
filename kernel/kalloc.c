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

#define MEGAPAGE_SIZE (2*1024*1024)
#ifndef NSUPERPAGES
#define NSUPERPAGES 16   
#endif

struct srun {
  struct srun *next;
};

struct {
  struct spinlock lock;
  struct srun *freelist;
} superpool;

void *superalloc(void);
void superfree(void *pa);

void
kinit()
{
  initlock(&kmem.lock, "kmem");
  initlock(&superpool.lock, "super");
  uint64 top = (uint64)PHYSTOP;
  uint64 reserve_bytes = (uint64)NSUPERPAGES * MEGAPAGE_SIZE;
  uint64 reserve_start = (top > reserve_bytes) ? (top - reserve_bytes) : 0;
  reserve_start = (reserve_start + MEGAPAGE_SIZE - 1) & ~(MEGAPAGE_SIZE - 1);
  if(reserve_start < (uint64)end){
    freerange(end, (void*)PHYSTOP);
    superpool.freelist = 0;
    return;
  }

  freerange(end, (void*)reserve_start);
  superpool.freelist = 0;
  uint64 p;
  for(p = reserve_start; p + MEGAPAGE_SIZE <= top; p += MEGAPAGE_SIZE){
    void *addr = (void*)p;
    struct srun *sr = (struct srun*)addr;
    memset(addr, 1, MEGAPAGE_SIZE);
    acquire(&superpool.lock);
    sr->next = superpool.freelist;
    superpool.freelist = sr;
    release(&superpool.lock);
  }
}
void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE)
    kfree(p);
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

  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);

  r = (struct run*)pa;

  acquire(&kmem.lock);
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
  return (void*)r;
}

void *
superalloc(void)
{
  struct srun *s;

  acquire(&superpool.lock);
  s = superpool.freelist;
  if(s)
    superpool.freelist = s->next;
  release(&superpool.lock);

  if(s)
    memset((char*)s, 5, MEGAPAGE_SIZE);
  return (void*)s;
}


void
superfree(void *pa)
{
  struct srun *s;

  if(pa == 0)
    panic("superfree: null");
  if(((uint64)pa % MEGAPAGE_SIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("superfree");

  memset(pa, 1, MEGAPAGE_SIZE);

  s = (struct srun*)pa;
  acquire(&superpool.lock);
  s->next = superpool.freelist;
  superpool.freelist = s;
  release(&superpool.lock);
}
