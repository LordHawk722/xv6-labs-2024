// Buffer cache.
//
// The buffer cache is a hash-table of buf structures holding
// cached copies of disk block contents.  Caching disk blocks
// in memory reduces the number of disk reads and also provides
// a synchronization point for disk blocks used by multiple processes.
//
// Interface:
// * To get a buffer for a particular disk block, call bread.
// * After changing buffer data, call bwrite to write it to disk.
// * When done with the buffer, call brelse.
// * Do not use the buffer after calling brelse.
// * Only one process at a time can use a buffer,
//     so do not keep them longer than necessary.

#include "types.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "riscv.h"
#include "defs.h"
#include "fs.h"
#include "buf.h"

#define NBKT 13

struct bucket {
  struct spinlock lock;
  struct buf *head; // singly-linked list of bufs in this bucket, head-inserted
};

static struct {
  struct spinlock lock; 
  struct buf buf[NBUF];

  // Linked list of all buffers, through prev/next.
  // Sorted by how recently the buffer was used.
  // head.next is most recent, head.prev is least.
  struct buf head;
} bcache;

static struct bucket buckets[NBKT];

// hash function for (dev, blockno) -> bucket index
static inline int
bhash(uint dev, uint blockno) {
  return (dev ^ blockno) % NBKT;
}

void
binit(void)
{
  struct buf *b;
  int i;
  
  initlock(&bcache.lock, "bcache");

  for (i = 0; i < NBKT; i++) {
    char name[16];
    snprintf(name, sizeof(name), "bcache.bucket%d", i);
    initlock(&buckets[i].lock, name);
    buckets[i].head = 0;
  }
  for (i = 0; i < NBUF; i++) {
    b = &bcache.buf[i];
    initsleeplock(&b->lock, "buffer");
    b->dev = -1;
    b->blockno = 0;
    b->valid = 0;
    b->refcnt = 0;
    b->next = 0;
    int bi = i % NBKT;
    acquire(&buckets[bi].lock);
    b->next = buckets[bi].head;
    buckets[bi].head = b;
    release(&buckets[bi].lock);
  }
}

// Helper: find buffer in bucket list; bucket lock must be held
static struct buf*
bget_from_bucket_locked(struct bucket *bk, uint dev, uint blockno)
{
  struct buf *b;
  for (b = bk->head; b != 0; b = b->next) {
    if (b->dev == dev && b->blockno == blockno)
      return b;
  }
  return 0;
}

// Look through buffer cache for block on device dev.
// If not found, allocate a buffer (evict an unused one).
// In either case, return locked buffer (sleep lock).
static struct buf*
bget(uint dev, uint blockno)
{
  int h = bhash(dev, blockno);
  struct buf *b;

  // 1) Fast path: lookup under bucket lock
  acquire(&buckets[h].lock);
  b = bget_from_bucket_locked(&buckets[h], dev, blockno);
  if (b) {
    b->refcnt++;
    release(&buckets[h].lock);
    acquiresleep(&b->lock);
    return b;
  }
  release(&buckets[h].lock);

  // 2) Miss: need to allocate/evict. Acquire global eviction lock.
  acquire(&bcache.lock);

  // re-check target bucket under bucket lock to avoid races
  acquire(&buckets[h].lock);
  b = bget_from_bucket_locked(&buckets[h], dev, blockno);
  if (b) {
    b->refcnt++;
    release(&buckets[h].lock);
    release(&bcache.lock);
    acquiresleep(&b->lock);
    return b;
  }
  release(&buckets[h].lock);

  // 3) Find a victim with refcnt==0 by scanning buckets.
  // We will, while holding bcache.lock, acquire a bucket lock
  // and search for a refcnt==0 buffer. If found, we will remove it
  // from that bucket and then insert it into target bucket (we may
  // need to acquire target bucket lock).
  struct buf *victim = 0;
  int victim_idx = -1;
  for (int i = 0; i < NBKT; i++) {
    acquire(&buckets[i].lock);
    // try to find buffer with refcnt==0 in this bucket
    struct buf *prev = 0;
    for (struct buf *t = buckets[i].head; t != 0; prev = t, t = t->next) {
      if (t->refcnt == 0) {
        // remove t from bucket list
        if (prev)
          prev->next = t->next;
        else
          buckets[i].head = t->next;
        victim = t;
        victim_idx = i;
        break;
      }
    }
    if (victim) {
      // we hold buckets[victim_idx].lock and bcache.lock
      break;
    } else {
      release(&buckets[i].lock);
    }
  }

  if (!victim) {
    // No free buffer found. This is unexpected in normal tests, but to be safe:
    // release bcache.lock and return 0 (or could sleep & retry).
    release(&bcache.lock);
    return 0;
  }

  // victim removed from its bucket; we still hold buckets[victim_idx].lock and bcache.lock

  // initialize victim for new mapping
  victim->dev = dev;
  victim->blockno = blockno;
  victim->valid = 0;
  victim->refcnt = 1;

  // insert victim into target bucket (h)
  if (victim_idx == h) {
    // same bucket: we already hold its lock
    victim->next = buckets[h].head;
    buckets[h].head = victim;
    // done with bucket lock
    release(&buckets[h].lock);
  } else {
    // different bucket: need to acquire target bucket lock before releasing victim bucket lock
    acquire(&buckets[h].lock);
    victim->next = buckets[h].head;
    buckets[h].head = victim;
    // release both bucket locks (we still hold bcache.lock)
    release(&buckets[h].lock);
    release(&buckets[victim_idx].lock);
  }

  // finished eviction, release global lock
  release(&bcache.lock);

  // caller expects the buffer to be locked with sleep lock
  acquiresleep(&victim->lock);
  return victim;
}

// Return a locked buf with the contents of the indicated block.
struct buf*
bread(uint dev, uint blockno)
{
  struct buf *b;

  b = bget(dev, blockno);
  if(!b->valid) {
    virtio_disk_rw(b, 0);
    b->valid = 1;
  }
  return b;
}

// Write b's contents to disk.  Must be locked.
void
bwrite(struct buf *b)
{
  if(!holdingsleep(&b->lock))
    panic("bwrite");
  virtio_disk_rw(b, 1);
}

// Release a locked buffer.
// In this design we only need bucket locks for refcnt list updates.
// We move MRU ordering out (no global LRU list).
void
brelse(struct buf *b)
{
  if(!holdingsleep(&b->lock))
    panic("brelse");

  releasesleep(&b->lock);

  int h = bhash(b->dev, b->blockno);

  acquire(&buckets[h].lock);
  b->refcnt--;
  if (b->refcnt < 0)
    panic("brelse: refcnt<0");
  if (b->refcnt == 0) {
    // notify any waiters that a buffer became free (evictor may be sleeping)
    wakeup(&bcache);
  }
  release(&buckets[h].lock);
}

void
bpin(struct buf *b) {
  int h = bhash(b->dev, b->blockno);
  acquire(&buckets[h].lock);
  b->refcnt++;
  release(&buckets[h].lock);
}

void
bunpin(struct buf *b) {
  int h = bhash(b->dev, b->blockno);
  acquire(&buckets[h].lock);
  b->refcnt--;
  if (b->refcnt < 0)
    panic("bunpin: refcnt<0");
  if (b->refcnt == 0)
    wakeup(&bcache);
  release(&buckets[h].lock);
}


