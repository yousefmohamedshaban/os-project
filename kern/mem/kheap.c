#include "kheap.h"

#include <inc/memlayout.h>
#include <inc/dynamic_allocator.h>
#include <kern/conc/sleeplock.h>
#include <kern/proc/user_environment.h>
#include <kern/mem/memory_manager.h>
#include "../conc/kspinlock.h"
#include "../conc/ksemaphore.h"
#include <kern/cpu/cpu.h>

struct FreeArea
{
    uint32 startVA;
    uint32 numberOfPages;

    LIST_ENTRY(FreeArea) prev_next_info;
};

LIST_HEAD(FreeAreaList, FreeArea);

struct FreeAreaList freeAreas;

struct FreeArea freeAreaRecords[NUM_OF_KHEAP_PAGES];
uint32 allocationPageCount[NUM_OF_KHEAP_PAGES];

bool IsBuddySysPageArr[NUM_OF_KHEAP_PAGES];
uint32 physicalToVirtual[1048576];


struct kspinlock heapPageLock;
struct kspinlock heapBuddyLock;



/************************************************************************************/
//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//
//TODO: [PROJECT'26.GM#2] KERNEL HEAP - [0] GIVEN FUNCTIONS
//==============================================
// [1] INITIALIZE KERNEL HEAP:
//==============================================
void kheap_init()
{
	//==================================================================================
	//DON'T CHANGE THESE LINES==========================================================
	//==================================================================================
	{
		buddy_init();
		set_kheap_strategy(KHP_PLACE_CUSTOMFIT);
		kheapPageAllocStart = KERNEL_HEAP_START;
		kheapPageAllocBreak = KERNEL_HEAP_START;
	}
	//==================================================================================
	//==================================================================================
	LIST_INIT(&freeAreas);

	init_kspinlock(&heapPageLock, "kheap pages");
	init_kspinlock(&heapBuddyLock, "kheap buddy");

}
/************************************************************************************/

//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//
/**************************************************/
/* BLOCK ALLOCATOR */
/**************************************************/
void* create_buddy_space()
{
	//TODO: [PROJECT'26.GM#2] KERNEL HEAP - [4] create_buddy_space
	//Your code is here
	//Comment the following line

	uint8 *VA = kmalloc(PAGE_SIZE);

	if(VA == NULL) return NULL;

	struct BlockMetaData* buddyBlock1 = (struct BlockMetaData*)VA;
	struct BlockMetaData* buddyBlock2 = (struct BlockMetaData*)(VA + PAGE_SIZE / 2);

	buddyBlock1->level = 11;
	buddyBlock1->is_free = 1;
	buddyBlock2->level = 11;
	buddyBlock2->is_free = 1;

	LIST_INSERT_TAIL(&freeBlockLists[11], buddyBlock1);
	LIST_INSERT_TAIL(&freeBlockLists[11], buddyBlock2);

	IsBuddySysPageArr[((uint32)VA - KERNEL_HEAP_START) / PAGE_SIZE] = 1;

	return VA;

}

void  delete_buddy_space(void *va)
{
	if (!va) return;

	uint32 blockVA = (uint32)va;
	uint32 pageVA = ROUNDDOWN(blockVA, PAGE_SIZE);

	if (pageVA < KERNEL_HEAP_START || pageVA >= KERNEL_HEAP_MAX)
	    return;

	uint32 page_idx = (pageVA - KERNEL_HEAP_START) / PAGE_SIZE;

	if (page_idx >= NUM_OF_KHEAP_PAGES)
	    return;

	if (!IsBuddySysPageArr[page_idx])
	    return;

	struct BlockMetaData *b1 = (struct BlockMetaData *)pageVA;
	struct BlockMetaData *b2 = (struct BlockMetaData *)(pageVA + BLOCK_SIZE(BUDDY_UPPER_LEVEL));
	struct BlockMetaData *curr = (struct BlockMetaData *)blockVA;

	if (curr != b1 && curr != b2)
	    return;

	if (curr->level != BUDDY_UPPER_LEVEL || !curr->is_free)
	    return;

	struct BlockMetaData *other = (curr == b1) ? b2 : b1;

	uint8 cur_in_list = 0, oth_in_list = 0;
	struct BlockMetaData *item;

	LIST_FOREACH(item, &freeBlockLists[BUDDY_UPPER_LEVEL], BlockMetaData)
	{
	    if (item == curr) cur_in_list = 1;
	    if (item == other) oth_in_list = 1;
	}

	if (other->level == BUDDY_UPPER_LEVEL && other->is_free)
	{
	    if (cur_in_list)
	        LIST_REMOVE(&freeBlockLists[BUDDY_UPPER_LEVEL], curr);

	    if (oth_in_list)
	        LIST_REMOVE(&freeBlockLists[BUDDY_UPPER_LEVEL], other);

	    IsBuddySysPageArr[page_idx] = 0;
	    kfree((void *)pageVA);
	    return;
	}

	if (!cur_in_list)
	{
	    LIST_INSERT_HEAD(&freeBlockLists[BUDDY_UPPER_LEVEL], curr);
	}
}

/**************************************************/
/* PAGE ALLOCATOR */
/**************************************************/
void* kmalloc(unsigned int size)
{
	//TODO: [PROJECT'26.GM#2] KERNEL HEAP - [6] kmalloc
	//Your code is here
	//Comment the following line

	if (size == 0) return NULL;

	if (size <= DYN_ALLOC_MAX_BLOCK_SIZE)
	{
		acquire_kspinlock(&heapBuddyLock);

		void* result = alloc_block(size);

		release_kspinlock(&heapBuddyLock);

		return result;
	}

	if (size > KERNEL_HEAP_MAX - KERNEL_HEAP_START) return NULL;

	uint32 requiredPages = size / PAGE_SIZE;
	if (size % PAGE_SIZE != 0) requiredPages++;

	uint32 requiredBytes = requiredPages * PAGE_SIZE;

	acquire_kspinlock(&heapPageLock);

	struct FreeArea* current;
	struct FreeArea* selected = NULL;

	LIST_FOREACH(current, &freeAreas, FreeArea)
	{
		if (current->numberOfPages < requiredPages) continue;

		if (selected == NULL)
		{
			selected = current;
		}
		else if (
			current->numberOfPages == requiredPages &&
			selected->numberOfPages != requiredPages)
		{
			selected = current;
		}
		else if (
			selected->numberOfPages != requiredPages &&
			current->numberOfPages > selected->numberOfPages)
		{
			selected = current;
		}
	}

	uint32 startVA;

	if (selected != NULL)
	{
		startVA = selected->startVA;
	}
	else
	{
		if (requiredBytes > KERNEL_HEAP_MAX - kheapPageAllocBreak)
		{
			release_kspinlock(&heapPageLock);
			return NULL;
		}

		startVA = kheapPageAllocBreak;
	}

	uint32 mappedPages = 0;

	while (mappedPages < requiredPages)
	{
		struct FrameInfo* ptrFrameInfo = NULL;

		allocate_frame(&ptrFrameInfo);

		uint32 currentVA = startVA + mappedPages * PAGE_SIZE;

		int result = map_frame(ptr_page_directory, ptrFrameInfo, currentVA, PERM_WRITEABLE | PERM_PRESENT);

		if (result == E_NO_MEM)
		{
			free_frame(ptrFrameInfo);
			break;
		}

		uint32 physicalAdd = to_physical_address(ptrFrameInfo);
		uint32 frameNumber = physicalAdd / PAGE_SIZE;
		physicalToVirtual[frameNumber] = currentVA;

		mappedPages++;
	}

	if (mappedPages != requiredPages)
	{
		for (uint32 i = 0; i < mappedPages; i++)
		{
			unmap_frame(ptr_page_directory, startVA + i * PAGE_SIZE);
		}

		release_kspinlock(&heapPageLock);

		return NULL;
	}

	if (selected != NULL)
	{
		uint32 oldPages = selected->numberOfPages;

		if (oldPages > requiredPages)
		{
			uint32 startOfRemainingVA = startVA + requiredBytes;

			uint32 newStartFreePage = (startOfRemainingVA - KERNEL_HEAP_START) / PAGE_SIZE;

			struct FreeArea* remaining = &freeAreaRecords[newStartFreePage];

			remaining->startVA = startOfRemainingVA;

			remaining->numberOfPages = oldPages - requiredPages;

			LIST_INSERT_BEFORE(&freeAreas, selected, remaining);
		}

		LIST_REMOVE(&freeAreas, selected);

		selected->startVA = 0;
		selected->numberOfPages = 0;
	}
	else
	{
		kheapPageAllocBreak += requiredBytes;
	}

	uint32 startIndex = (startVA - KERNEL_HEAP_START) / PAGE_SIZE;

	allocationPageCount[startIndex] = requiredPages;

	release_kspinlock(&heapPageLock);

	return (void*)startVA;


	/*EFFICIENT IMPLEMENTATION ~O(#FREE BLOCKS + #ALLOCATED PAGES) IS REQUIRED */

}

void kfree(void* virtual_address)
{
	//TODO: [PROJECT'26.GM#2] KERNEL HEAP - [7] kfree
	//Your code is here
	//Comment the following line

	if (!virtual_address) // null check
	    return;

	uint32 VA = (uint32)virtual_address;

	if (VA < KERNEL_HEAP_START || VA >= KERNEL_HEAP_MAX)
	    return;

	uint32 pIdx = (VA - KERNEL_HEAP_START) / PAGE_SIZE;

	if (pIdx >= NUM_OF_KHEAP_PAGES)
	    return;

	uint32 pageVA = KERNEL_HEAP_START + pIdx * PAGE_SIZE;

	if (IsBuddySysPageArr[pIdx])
	{
	    acquire_kspinlock(&heapBuddyLock);

	    if (IsBuddySysPageArr[pIdx])
	    {
	        uint32 metaVA = VA - META_DATA_SIZE;

	        if (metaVA >= pageVA && metaVA < pageVA + PAGE_SIZE)
	        {
	            struct BlockMetaData *b = (struct BlockMetaData *)metaVA;

	            if (b->level >= BUDDY_LOWER_LEVEL &&
	                b->level <= BUDDY_UPPER_LEVEL &&
	                !b->is_free)
	            {
	                free_block(virtual_address);

	                struct BlockMetaData *firstArena =
	                    (struct BlockMetaData *)pageVA;

	                struct BlockMetaData *secondArena =
	                    (struct BlockMetaData *)
	                    (pageVA + BLOCK_SIZE(BUDDY_UPPER_LEVEL));

	                if (firstArena->level == BUDDY_UPPER_LEVEL &&
	                    firstArena->is_free &&
	                    secondArena->level == BUDDY_UPPER_LEVEL &&
	                    secondArena->is_free)
	                {
	                    delete_buddy_space((void *)pageVA);
	                }
	            }
	        }

	        release_kspinlock(&heapBuddyLock);
	        return;
	    }

	    release_kspinlock(&heapBuddyLock);
	}

	if (VA % PAGE_SIZE != 0)
	    return;

	acquire_kspinlock(&heapPageLock);

	uint32 p_cnt = allocationPageCount[pIdx];

	if (p_cnt == 0 || p_cnt > NUM_OF_KHEAP_PAGES - pIdx)
	{
	    release_kspinlock(&heapPageLock);
	    return;
	}

	for (uint32 i = 0; i < p_cnt; i++)
	{
	    uint32 currentVA = VA + i * PAGE_SIZE;
	    uint32 *ptrPageTable = NULL;

	    struct FrameInfo *finfo = get_frame_info(ptr_page_directory, currentVA, &ptrPageTable);

	    if (finfo != NULL)
	    {
	        uint32 pa = to_physical_address(finfo);
	        uint32 fnum = pa / PAGE_SIZE;

	        if (fnum < sizeof(physicalToVirtual) / sizeof(physicalToVirtual[0]))
	        {
	            if (physicalToVirtual[fnum] == currentVA)
	            {
	                physicalToVirtual[fnum] = 0;
	            }
	        }

	        unmap_frame(ptr_page_directory, currentVA);
	    }

	    allocationPageCount[pIdx + i] = 0;
	}

	struct FreeArea *prev = NULL;
	struct FreeArea *nxt = NULL;
	struct FreeArea *curr;

	uint32 freedEndVA = VA + p_cnt * PAGE_SIZE;

	LIST_FOREACH(curr, &freeAreas, FreeArea)
	{
	    uint32 endVA = curr->startVA + curr->numberOfPages * PAGE_SIZE;

	    if (endVA == VA)
	        prev = curr;

	    if (curr->startVA == freedEndVA)
	        nxt = curr;
	}

	struct FreeArea *newArea = &freeAreaRecords[pIdx];

	if (prev != NULL && nxt != NULL)
	{
	    prev->numberOfPages += p_cnt + nxt->numberOfPages;
	    LIST_REMOVE(&freeAreas, nxt);
	    nxt->startVA = 0;
	    nxt->numberOfPages = 0;
	}
	else if (prev != NULL)
	{
	    prev->numberOfPages += p_cnt;
	}
	else if (nxt != NULL)
	{
	    uint32 nextPages = nxt->numberOfPages;
	    LIST_REMOVE(&freeAreas, nxt);

	    newArea->startVA = VA;
	    newArea->numberOfPages = p_cnt + nextPages;

	    LIST_INSERT_TAIL(&freeAreas, newArea);

	    nxt->startVA = 0;
	    nxt->numberOfPages = 0;
	}
	else
	{
	    newArea->startVA = VA;
	    newArea->numberOfPages = p_cnt;

	    LIST_INSERT_TAIL(&freeAreas, newArea);
	}

	while (1)
	{
	    struct FreeArea *tailArea = NULL;

	    LIST_FOREACH(curr, &freeAreas, FreeArea)
	    {
	        uint32 endVA = curr->startVA + curr->numberOfPages * PAGE_SIZE;

	        if (endVA == kheapPageAllocBreak)
	        {
	            tailArea = curr;
	            break;
	        }
	    }

	    if (tailArea == NULL)
	        break;

	    kheapPageAllocBreak = tailArea->startVA;
	    LIST_REMOVE(&freeAreas, tailArea);

	    tailArea->startVA = 0;
	    tailArea->numberOfPages = 0;
	}

	release_kspinlock(&heapPageLock);

	/*EFFICIENT IMPLEMENTATION ~O(#FREE BLOCKS + #FREED PAGES) IS REQUIRED */

}

unsigned int kheap_physical_address(unsigned int virtual_address)
{
	//TODO: [PROJECT'26.GM#2] KERNEL HEAP - [8] kheap_physical_address
	//Your code is here
	//Comment the following line

	uint32 *ptrPageTable;
	struct FrameInfo* ptrFrameInfo = get_frame_info(ptr_page_directory, virtual_address, &ptrPageTable);

	if(ptrFrameInfo == NULL) return 0;

	uint32 *PTE = &ptrPageTable[PTX(virtual_address)];
	if(!(*PTE & PERM_PRESENT)) return 0;

	uint32 physicalAdd = to_physical_address(ptrFrameInfo);
    uint32 pageOffset = virtual_address % PAGE_SIZE;

    uint32 ret = physicalAdd + pageOffset;

    return ret;

	/*EFFICIENT IMPLEMENTATION ~O(1) IS REQUIRED */
}

unsigned int kheap_virtual_address(unsigned int physical_address)
{
	//TODO: [PROJECT'26.GM#2] KERNEL HEAP - [9] kheap_virtual_address
	//Your code is here
	//Comment the following line
	uint32 frameNumber = physical_address / PAGE_SIZE;
	uint32 VA = physicalToVirtual[frameNumber];

	if(VA == 0) return 0;

	uint32 offset = physical_address % PAGE_SIZE;
	uint32 ret = VA + offset;

	return ret;

	/*EFFICIENT IMPLEMENTATION ~O(1) IS REQUIRED */
}

//=================================================================================//
//============================== BONUS FUNCTION ===================================//
//=================================================================================//
// krealloc():

//	Attempts to resize the allocated space at "virtual_address" to "new_size" bytes,
//	possibly moving it in the heap.
//	If successful, returns the new virtual_address, in which case the old virtual_address must no longer be accessed.
//	On failure, returns a null pointer, and the old virtual_address remains valid.

//	A call with virtual_address = null is equivalent to kmalloc().
//	A call with new_size = zero is equivalent to kfree().
void *krealloc(void *virtual_address, uint32 new_size)
{
	//TODO: [PROJECT'26.BONUS#1] KERNEL REALLOC - krealloc
	//Your code is here
	//Comment the following line

//	if(virtual_address == NULL) return kmalloc(new_size);
//	if(new_size == 0) return kfree(virtual_address);
//
//	uint32 pageIndex = ((uint32)virtual_address - KERNEL_HEAP_START) / PAGE_SIZE;
//	uint32 oldUsableSize;
//
//	if(IsBuddySysPageArr[pageIndex]){
//		struct BlockMetaData *block =(struct BlockMetaData *)((uint8 *)virtual_address - META_DATA_SIZE);
//
//		if (block->level < BUDDY_LOWER_LEVEL || block->level > BUDDY_UPPER_LEVEL) return 0;
//		oldUsableSize = BLOCK_SIZE(block->level) - META_DATA_SIZE;
//
//	}
//	else
//	{
//	    uint32 pageCount = allocationPageCount[pageIndex];
//
//	    if (pageCount == 0) return NULL;
//
//	    oldUsableSize = pageCount * PAGE_SIZE;
//	}
//
//	// buddy to buddy allocation
//	if(oldUsableSize <= DYN_ALLOC_MAX_BLOCK_SIZE && new_size <= DYN_ALLOC_MAX_BLOCK_SIZE ){
//
//	}
//
//	// page to page allocation
//	else if (!IsBuddySysPageArr[pageIndex] && new_size > DYN_ALLOC_MAX_BLOCK_SIZE){
//
//		uint32 VA = (uint32)virtual_address;
//		uint32 sizeDiff = abs(oldUsableSize - new_size);
//		uint32 pageCount = allocationPageCount[pageIndex];
//		uint32 newPageCount = new_size / PAGE_SIZE;
//
//		if (new_size % PAGE_SIZE != 0) newPageCount++;
//
//		if(pageCount == newPageCount) return virtual_address;
//
//		if(newPageCount < pageCount){
//
//			uint32 tailVA = VA + newPageCount * PAGE_SIZE;
//			uint32 tailIndex = pageIndex + newPageCount;
//
//			aquire_kspinlock(&heapPageLock);
//
//			allocationPageCount[pageIndex] = newPageCount;
//			allocationPageCount[tailIndex] = pageCount - newPageCount;
//
//			release_kspinlock(&heapPageLock);
//			kfree(tailVA);
//			return VA;
//
//		}
//
//		else{
//			uint32 extraPages = newPageCount - pageCount;
//			uint32 nextVA = VA + pageCount * PAGE_SIZE;
//
//
//		}
//	}
//
//	else{
//		int VA = kmallock(new_size);
//		if(VA == NULL) return NULL;
//	}

	panic("krealloc() is not implemented yet...!!");
}
