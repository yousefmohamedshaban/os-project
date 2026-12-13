#include <inc/lib.h>

struct uFreeArea
{
    uint32 startVA;
    uint32 numberOfPages;

    LIST_ENTRY(uFreeArea) prev_next_info;
};

LIST_HEAD(uFreeAreaList, uFreeArea);

struct uFreeAreaList uFreeAreas;

struct uFreeArea uFreeAreaRecords[NUM_OF_UHEAP_PAGES];

uint32 uAllocationPageCount[NUM_OF_UHEAP_PAGES];

bool uIsBuddySysPageArr[NUM_OF_UHEAP_PAGES];

struct uspinlock uHeapPageLock;
struct uspinlock uHeapBuddyLock;

/************************************************************************************/
//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//
//TODO: [PROJECT'26.IM#2] USER HEAP - [0] GIVEN FUNCTION
int __firstTimeFlag = 1;
void uheap_init()
{
	if(__firstTimeFlag)
	{
		buddy_init();
		uheapPlaceStrategy = sys_get_uheap_strategy();
		uheapPageAllocStart = USER_HEAP_START;
		uheapPageAllocBreak = USER_HEAP_START;
		// my stuff
		LIST_INIT(&uFreeAreas);
		init_uspinlock(&uHeapPageLock, "uheap pages", 1);
		init_uspinlock(&uHeapBuddyLock, "uheap buddy", 1);
		__firstTimeFlag = 0;
	}

}
/************************************************************************************/

//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//

/**************************************************/
/* BLOCK ALLOCATOR */
/**************************************************/
//=================================
// [1] CREATE NEW BUDDY SPACE:
//=================================
void* create_buddy_space()
{
	//TODO: [PROJECT'26.IM#2] USER HEAP - [1] create_buddy_space
	//Your code is here
	//Comment the following line

	uint8 *VA = malloc(PAGE_SIZE);

	if(VA == NULL) return NULL;

	struct BlockMetaData* buddyBlock1 = (struct BlockMetaData*)VA;
	struct BlockMetaData* buddyBlock2 = (struct BlockMetaData*)(VA + PAGE_SIZE / 2);

	buddyBlock1->level = 11;
	buddyBlock1->is_free = 1;
	buddyBlock2->level = 11;
	buddyBlock2->is_free = 1;

	LIST_INSERT_TAIL(&freeBlockLists[11], buddyBlock1);
	LIST_INSERT_TAIL(&freeBlockLists[11], buddyBlock2);

	uIsBuddySysPageArr[((uint32)VA - USER_HEAP_START) / PAGE_SIZE] = 1;

	return VA;

	//panic("create_buddy_space() is not implemented yet...!!");
}
//=================================
// [2] DELETE EXISTING BUDDY SPACE:
//=================================
void  delete_buddy_space(void *va)
{
	//TODO: [PROJECT'26.IM#2] USER HEAP - [2] delete_buddy_space
	//Your code is here
	//Comment the following line

	uint32 VA = (uint32)va;

	if (VA < USER_HEAP_START || VA >= USER_HEAP_MAX) return;

	uint32 pageIndex = (VA - USER_HEAP_START) / PAGE_SIZE;

	if (!uIsBuddySysPageArr[pageIndex]) return;

	struct BlockMetaData* block1 = (struct BlockMetaData*)VA;
	struct BlockMetaData* block2 = (struct BlockMetaData*)(VA + BLOCK_SIZE(BUDDY_UPPER_LEVEL));

	if (!block1->is_free || block1->level != 11) return;
	if (!block2->is_free || block2->level != 11) return;

	LIST_REMOVE(&freeBlockLists[11], block1);
	LIST_REMOVE(&freeBlockLists[11], block2);


	uIsBuddySysPageArr[pageIndex] = 0;

	free(va);

}

/**************************************************/
/* PAGE ALLOCATOR */
/**************************************************/
//=================================
// [3] ALLOCATE SPACE IN USER HEAP:
//=================================

void* malloc(uint32 size)
{
	//==============================================================
	//DON'T CHANGE THIS CODE========================================
	uheap_init();
	if (size == 0) return NULL ;
	//==============================================================
	//TODO: [PROJECT'26.IM#2] USER HEAP - [3] malloc
	//Your code is here
	//Comment the following line

	if (size <= DYN_ALLOC_MAX_BLOCK_SIZE) {
		acquire_uspinlock(&uHeapBuddyLock);

		void* result = alloc_block(size);

		release_uspinlock(&uHeapBuddyLock);

		return result;
	}
	else {
		uint32 requiredPages = size / PAGE_SIZE;
		if (size % PAGE_SIZE != 0) requiredPages++;

		if (size > USER_HEAP_MAX - USER_HEAP_START) return NULL;

		uint32 requiredBytes = requiredPages * PAGE_SIZE;

		acquire_uspinlock(&uHeapPageLock);

		struct uFreeArea* current;
		struct uFreeArea* selected = NULL;

		LIST_FOREACH(current, &uFreeAreas, uFreeArea) {
			if (current->numberOfPages < requiredPages) continue;

			if(selected == NULL) selected = current;

			else if(
				current->numberOfPages == requiredPages &&
				selected->numberOfPages != requiredPages)
				 {
					selected = current;
				 }

			else if (
				current->numberOfPages > selected->numberOfPages &&
				selected->numberOfPages != requiredPages)
			{
				selected = current;
			}
		}

		uint32 startVA;

		if (selected != NULL) {
			startVA = selected->startVA;
		}
		else {
			if (requiredBytes > USER_HEAP_MAX - uheapPageAllocBreak) {
				release_uspinlock(&uHeapPageLock);
				return NULL;
			}

			startVA = uheapPageAllocBreak;
		}

		sys_allocate_user_mem(startVA, requiredBytes);

		if (selected != NULL)
		{
			uint32 oldPages = selected->numberOfPages;

			if (oldPages > requiredPages)
			{
				uint32 startOfRemainingVA = startVA + requiredBytes;

				uint32 newStartFreePage = (startOfRemainingVA - USER_HEAP_START) / PAGE_SIZE;

				struct uFreeArea* remaining = &uFreeAreaRecords[newStartFreePage];

				remaining->startVA = startOfRemainingVA;

				remaining->numberOfPages = oldPages - requiredPages;

				LIST_INSERT_BEFORE(&uFreeAreas, selected, remaining);
			}

			LIST_REMOVE(&uFreeAreas, selected);

			selected->startVA = 0;
			selected->numberOfPages = 0;
		}
		else uheapPageAllocBreak += requiredBytes;

		uint32 startIndex = (startVA - USER_HEAP_START) / PAGE_SIZE;

		uAllocationPageCount[startIndex] = requiredPages;

		release_uspinlock(&uHeapPageLock);

		return (void*)startVA;
	}

	//panic("malloc() is not implemented yet...!!");
}

//=================================
// [4] FREE SPACE FROM USER HEAP:
//=================================
void free(void* virtual_address)
{
	//TODO: [PROJECT'26.IM#2] USER HEAP - [5] free
	//Your code is here
	//Comment the following line

	uint32 VA = (uint32)virtual_address;

	if (VA < USER_HEAP_START || VA >= USER_HEAP_MAX){
		panic("invalid address");
	}

	uint32 pageIndex = (VA - USER_HEAP_START) / PAGE_SIZE;

	if (uIsBuddySysPageArr[pageIndex]) {
		acquire_uspinlock(&uHeapBuddyLock);

		free_block(virtual_address);
		delete_buddy_space((void*)ROUNDDOWN(VA, PAGE_SIZE));

		release_uspinlock(&uHeapBuddyLock);

		return;
	}

	acquire_uspinlock(&uHeapPageLock);

	uint32 numberOfPages = uAllocationPageCount[pageIndex];
	if(numberOfPages == 0){
		release_uspinlock(&uHeapPageLock);
		panic("it is already free ya m3aleeeem");
	}

	sys_free_user_mem(VA, numberOfPages * PAGE_SIZE);

	uint32 startVA = VA;
	uint32 pages = numberOfPages;

	uint32 endVA = startVA + pages * PAGE_SIZE;
	if (endVA < USER_HEAP_MAX) {
		struct uFreeArea* right =&uFreeAreaRecords[(endVA - USER_HEAP_START) / PAGE_SIZE];

		if (right->numberOfPages != 0) {
			pages += right->numberOfPages;

			LIST_REMOVE(&uFreeAreas, right);

			right->startVA = 0;
			right->numberOfPages = 0;
		}
	}

	struct uFreeArea* current;
	struct uFreeArea* left = NULL;
	LIST_FOREACH(current, &uFreeAreas, uFreeArea) {
		if (current->startVA + current->numberOfPages * PAGE_SIZE == startVA) {
			left = current;
			break;
		}
	}

	if (left != NULL) {
		LIST_REMOVE(&uFreeAreas, left);

		startVA = left->startVA;
		pages += left->numberOfPages;

		left->startVA = 0;
		left->numberOfPages = 0;
	}

	if (startVA + pages * PAGE_SIZE == uheapPageAllocBreak) {
		uheapPageAllocBreak = startVA;
	}
	else {
		struct uFreeArea* record =&uFreeAreaRecords[(startVA - USER_HEAP_START) / PAGE_SIZE];

		record->startVA = startVA;
		record->numberOfPages = pages;

		LIST_INSERT_HEAD(&uFreeAreas, record);
	}

	uAllocationPageCount[pageIndex] = 0;

	release_uspinlock(&uHeapPageLock);

}

//=================================
// [5] ALLOCATE SHARED VARIABLE:
//=================================

static int validate_name(char *name)
{
	if (name == NULL || name[0] == '\0' || strnlen(name, NAMELEN) >= NAMELEN)
		return 0;
	return 1;
}

static uint32 __uheap_find_pages(uint32 reqPages, struct uFreeArea** outArea)
{
	*outArea = NULL;

	struct uFreeArea* curr;
	struct uFreeArea* best = NULL;
	LIST_FOREACH(curr, &uFreeAreas, uFreeArea)
	{
		if (curr->numberOfPages < reqPages) continue;

		if (best == NULL)
			best = curr;
		else if (curr->numberOfPages == reqPages && best->numberOfPages != reqPages)
			best = curr;
		else if (best->numberOfPages != reqPages && curr->numberOfPages > best->numberOfPages)
			best = curr;
	}

	if (best != NULL)
	{
		*outArea = best;
		return best->startVA;
	}

	if (reqPages > (USER_HEAP_MAX - uheapPageAllocBreak) / PAGE_SIZE)
		return 0;
	return uheapPageAllocBreak;
}

static void __uheap_commit_pages(uint32 startVA, uint32 reqPages, struct uFreeArea* selected)
{
	if (selected != NULL)
	{
		uint32 oldPages = selected->numberOfPages;
		if (oldPages > reqPages)
		{
			uint32 remVA = startVA + reqPages * PAGE_SIZE;
			struct uFreeArea* remArea = &uFreeAreaRecords[(remVA - USER_HEAP_START) / PAGE_SIZE];
			remArea->startVA = remVA;
			remArea->numberOfPages = oldPages - reqPages;
			LIST_INSERT_BEFORE(&uFreeAreas, selected, remArea);
		}
		LIST_REMOVE(&uFreeAreas, selected);
		selected->startVA = 0;
		selected->numberOfPages = 0;
	}
	else
	{
		uheapPageAllocBreak += reqPages * PAGE_SIZE;
	}
	uAllocationPageCount[(startVA - USER_HEAP_START) / PAGE_SIZE] = reqPages;
}

void* smalloc(char *sharedVarName, uint32 size, uint8 isWritable)
{
        //==============================================================
        //DON'T CHANGE THIS CODE========================================
        uheap_init();
        if (size == 0) return NULL ;
        //==============================================================

	if (!validate_name(sharedVarName))
		return NULL;
	if (size > USER_HEAP_MAX - uheapPageAllocStart)
		return NULL;
	uint32 reqPages = ROUNDUP(size, PAGE_SIZE) / PAGE_SIZE;

	struct uFreeArea* area = NULL;
	uint32 startVA = __uheap_find_pages(reqPages, &area);
	if (startVA == 0)
		return NULL;

	int ret = sys_create_shared_object(sharedVarName, size, isWritable, (void*) startVA);
	if (ret < 0)
		return NULL;

	__uheap_commit_pages(startVA, reqPages, area);
	return (void*) startVA;
}


//========================================
// [6] SHARE ON ALLOCATED SHARED VARIABLE:
//========================================
void* sget(int32 ownerEnvID, char *sharedVarName)
{
	//==============================================================
	//DON'T CHANGE THIS CODE========================================
	uheap_init();
	//==============================================================

	if (!validate_name(sharedVarName))
		return NULL;

	int sz = 0;
	int sID = sys_get_share_info(ownerEnvID, sharedVarName, &sz);
	if (sID < 0 || sz <= 0)
		return NULL;

	uint32 reqPages = ROUNDUP((uint32)sz, PAGE_SIZE) / PAGE_SIZE;

	struct uFreeArea* area = NULL;
	uint32 startVA = __uheap_find_pages(reqPages, &area);
	if (startVA == 0)
		return NULL;

	if (sys_get_shared_object(sID, (void*) startVA) < 0)
		return NULL;

	__uheap_commit_pages(startVA, reqPages, area);
	return (void*) startVA;
}




//==================================================================================//
//============================== BONUS FUNCTIONS ===================================//
//==================================================================================//
//=================================
// FREE SHARED VARIABLE:
//=================================
void sfree(void* virtual_address)
{
	//TODO: [PROJECT'26.BONUS#4] EXIT #2 - [3] Free Shared Variables (sfree)
	//Your code is here
	//Comment the following line
	panic("sfree() is not implemented yet...!!");
}
