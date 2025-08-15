// kernel/kalloc.c
// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"
#include "proc.h"   // for cpuid(), push_off(), pop_off()

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel. defined by kernel.ld.

struct run {
  struct run *next;
};

/*
 * Per-CPU free lists to reduce contention.
 */
struct kmem {
  struct spinlock lock;
  struct run *freelist;
};

static struct kmem kmem_arr[NCPU];

void
kinit(void)
{
  for (int i = 0; i < NCPU; i++) {
    char name[16];
    snprintf(name, sizeof(name), "kmem%d", i); 
    initlock(&kmem_arr[i].lock, name);
    kmem_arr[i].freelist = 0;
  }
  freerange(end, (void*)PHYSTOP);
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
// which normally should have been returned by a call to kalloc().
void
kfree(void *pa)
{
  struct run *r;

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");

  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);

  r = (struct run*)pa;

  // determine current cpu id safely
  push_off();
  int id = cpuid();

  acquire(&kmem_arr[id].lock);
  r->next = kmem_arr[id].freelist;
  kmem_arr[id].freelist = r;
  release(&kmem_arr[id].lock);

  pop_off();
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void*
kalloc(void)
{
  struct run *r;

  // Fast path: try local cpu freelist first.
  push_off();
  int id = cpuid();

  acquire(&kmem_arr[id].lock);
  r = kmem_arr[id].freelist;
  if (r) {
    kmem_arr[id].freelist = r->next;
    release(&kmem_arr[id].lock);
    pop_off();
    memset((char*)r, 5, PGSIZE); // fill with junk
    return (void*)r;
  }
  release(&kmem_arr[id].lock);

  // Slow path: try to steal roughly half of some other CPU's freelist.
  for (int i = 0; i < NCPU; i++) {
    if (i == id) continue;

    // Acquire victim lock and inspect list under lock
    acquire(&kmem_arr[i].lock);
    struct run *victim_head = kmem_arr[i].freelist;
    if (victim_head == 0) {
      // nothing to steal from this CPU
      release(&kmem_arr[i].lock);
      continue;
    }

    // If victim has only one element, steal it entirely.
    if (victim_head->next == 0) {
      // take single node
      kmem_arr[i].freelist = 0;
      release(&kmem_arr[i].lock);

      // attach single node to local freelist
      acquire(&kmem_arr[id].lock);
      victim_head->next = kmem_arr[id].freelist;
      kmem_arr[id].freelist = victim_head;

      // pop one and return
      r = kmem_arr[id].freelist;
      if (r) {
        kmem_arr[id].freelist = r->next;
        release(&kmem_arr[id].lock);
        pop_off();
        memset((char*)r, 5, PGSIZE);
        return (void*)r;
      }
      release(&kmem_arr[id].lock);
      continue;
    }

    // Victim has >= 2 nodes: split roughly in half.
    // We'll find the midpoint under victim lock, detach second half.
    struct run *slow = victim_head;
    struct run *fast = victim_head->next;
    while (fast && fast->next) {
      slow = slow->next;
      fast = fast->next->next;
    }
    // now slow is end of first half
    struct run *second_half = slow->next;
    slow->next = 0; // first half stays with victim
    // update victim freelist to the first half
    kmem_arr[i].freelist = victim_head;
    release(&kmem_arr[i].lock);

    // attach second_half to local freelist
    acquire(&kmem_arr[id].lock);
    struct run *tail = second_half;
    while (tail->next)
      tail = tail->next;
    tail->next = kmem_arr[id].freelist;
    kmem_arr[id].freelist = second_half;
    r = kmem_arr[id].freelist;
    if (r) {
      kmem_arr[id].freelist = r->next;
      release(&kmem_arr[id].lock);
      pop_off();
      memset((char*)r, 5, PGSIZE);
      return (void*)r;
    }
    // If we didn't get one (unlikely), release and continue
    release(&kmem_arr[id].lock);
  }

  // nothing available anywhere
  pop_off();
  return 0;
}
