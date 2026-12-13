#include <inc/memlayout.h>
#include "shared_memory_manager.h"

#include <inc/mmu.h>
#include <inc/error.h>
#include <inc/string.h>
#include <inc/assert.h>
#include <inc/queue.h>
#include <inc/syscall.h>
#include <inc/environment_definitions.h>
#include <kern/cpu/cpu.h>
#include <kern/proc/user_environment.h>
#include "kheap.h"
#include "memory_manager.h"

void free_share(struct Share* ptrShare);
struct Share* alloc_share(int32 ownerID, char* shareName, uint32 size, uint8 isWritable);

/************************************************************************************/
//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//
//TODO: [PROJECT'26.IM#6] SHARED MEMORY - [0] GIVEN FUNCTIONS
//===========================
// [1] INITIALIZE SHARES:
//===========================
//Initialize the list and the corresponding lock

#define SHR_MAX_TABLES ((USER_HEAP_MAX - USER_HEAP_START) / PTSIZE)
#define SHR_MASK_WORDS ((SHR_MAX_TABLES + 31) / 32)

static int shr_range_is_unmapped(uint32* dir, uint32 startVA, uint32 numOfPages)
{
	for (uint32 i = 0; i < numOfPages; i++)
	{
		uint32 va = startVA + i * PAGE_SIZE;
		if ((dir[PDX(va)] & PERM_PRESENT) == 0)
			continue;
		uint32* ptr_table = NULL;
		get_page_table(dir, va, &ptr_table);
		if (ptr_table != NULL && (ptr_table[PTX(va)] & PERM_PRESENT))
			return 0;
	}
	return 1;
}

static void shr_rollback(uint32* dir, uint32 startVA, uint32 mappedPages, uint32* newTables)
{
	for (uint32 i = 0; i < mappedPages; i++)
	{
		uint32 va = startVA + i * PAGE_SIZE;
		unmap_frame(dir, va);
		pt_set_page_permissions(dir, va, 0, PERM_UHPAGE);
	}
	for (uint32 t = 0; t < SHR_MAX_TABLES; t++)
	{
		if (newTables[t / 32] & (1u << (t % 32)))
			del_page_table(dir, USER_HEAP_START + t * PTSIZE);
	}
}

static int shr_map_frame(uint32* dir, struct FrameInfo* frame, uint32 va, uint32 perms, uint32* newTables)
{
	if ((dir[PDX(va)] & PERM_PRESENT) == 0)
	{
		uint32 t = (va - USER_HEAP_START) / PTSIZE;
		if (map_frame(dir, frame, va, perms) != 0)
			return -1;
		newTables[t / 32] |= (1u << (t % 32));
		return 0;
	}
	return map_frame(dir, frame, va, perms);
}

void sharing_init()
{
#if USE_KHEAP
	LIST_INIT(&AllShares.shares_list) ;
	init_kspinlock(&AllShares.shareslock, "shares lock");
#else
	panic("not handled when KERN HEAP is disabled");
#endif
}
//===========================
// [2] Allocate ShareHandle:
//===========================
//Allocate ShareHandle object from the local storage of the given env
//Return:
//	a) if found: new ShareHandle object
//	b) else: NULL
struct ShareHandle* allocate_share_handle(struct Env* e)
{
	struct ShareHandle* handle = LIST_FIRST(&(e->__fshl__));
	if (handle == NULL) return NULL;
	LIST_REMOVE(&(e->__fshl__), handle);
	return handle;
}
//===========================
// [3] Free ShareHandle:
//===========================
//Free ShareHandle object by adding it to the local storage of the given env
void free_share_handle(struct Env* e, struct ShareHandle* shareHandle)
{
	if (shareHandle == NULL) return ;
	memset(shareHandle, 0, sizeof(struct ShareHandle));
	LIST_INSERT_HEAD(&(e->__fshl__), shareHandle);
}
//=========================
// [4] Find Share Object:
//=========================
//Search for the given shared object in the "shareHandles" of the owner env
//Return:
//	a) if found: ID of the shared object
//	b) else: E_SHARED_MEM_NOT_EXISTS
int find_share(int32 ownerID, char* name)
{
#if USE_KHEAP
	struct Env* ownerEnv;
	envid2env(ownerID, &ownerEnv, 0);

	int ret = E_SHARED_MEM_NOT_EXISTS;
	struct ShareHandle* shrHandle = NULL;
	acquire_kspinlock(&(ownerEnv->shareHandles.handleslock));
	{
		LIST_FOREACH(shrHandle, &(ownerEnv->shareHandles.share_handles_list), ShareHandle)
		{
			if(strcmp(name, shrHandle->name)==0)
			{
				ret = shrHandle->ID;
				break;
			}
		}
	}
	release_kspinlock(&(ownerEnv->shareHandles.handleslock));
	return ret;
#else
	panic("not handled when KERN HEAP is disabled");
#endif
}
/************************************************************************************/


//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//

//=====================================
// [1] Alloc & Initialize Share Object:
//=====================================
//Allocates a new shared object and initialize its member
//It dynamically creates the "framesStorage"
//Return: allocatedObject (pointer to struct Share) passed by reference

struct Share* alloc_share(int32 ownerID, char* shareName, uint32 size, uint8 isWritable)
{
	struct Share* share = (struct Share*) kmalloc(sizeof(struct Share));
	if (share == NULL)
		return NULL;
	memset(share, 0, sizeof(struct Share));

	uint32 numOfPages = ROUNDUP(size, PAGE_SIZE) / PAGE_SIZE;
	share->framesStorage = (struct FrameInfo**) kmalloc(numOfPages * sizeof(struct FrameInfo*));
	if (share->framesStorage == NULL)
	{
		kfree(share);
		return NULL;
	}
	memset(share->framesStorage, 0, numOfPages * sizeof(struct FrameInfo*));

	share->ownerID = ownerID;
	strncpy(share->name, shareName, NAMELEN - 1);
	share->name[NAMELEN - 1] = '\0';
	share->size = size;
	share->ID = (int32) ((uint32) share & 0x7FFFFFFF);
	share->references = 1;
	share->isWritable = isWritable;
	share->handle = NULL;

	return share;
}


//=========================
// [2] Create Share Object:
//=========================
int create_shared_object(int32 ownerID, char* shareName, uint32 size, uint8 isWritable, void* virtual_address)
{
	struct Env* myenv = get_cpu_proc();

	uint32 startVA = (uint32) virtual_address;
	if (size == 0 || startVA % PAGE_SIZE != 0 ||
		startVA < USER_HEAP_START || startVA >= USER_HEAP_MAX ||
		size > USER_HEAP_MAX - startVA)
		return E_NO_SHARE;
	uint32 numOfPages = ROUNDUP(size, PAGE_SIZE) / PAGE_SIZE;

	if (find_share(ownerID, shareName) != E_SHARED_MEM_NOT_EXISTS)
		return E_SHARED_MEM_EXISTS;

	if (!shr_range_is_unmapped(myenv->env_page_directory, startVA, numOfPages))
		return E_NO_SHARE;

	struct ShareHandle* handle = allocate_share_handle(myenv);
	if (handle == NULL)
		return E_NO_SHARE_HANDLE;

	struct Share* share = alloc_share(ownerID, shareName, size, isWritable);
	if (share == NULL)
	{
		free_share_handle(myenv, handle);
		return E_NO_SHARE;
	}

	uint32 perms = PERM_USER | PERM_UHPAGE | PERM_WRITEABLE;
	uint32 newTables[SHR_MASK_WORDS];
	memset(newTables, 0, sizeof(newTables));
	uint32 mapped = 0;
	for (; mapped < numOfPages; mapped++)
	{
		struct FrameInfo* frame = NULL;
		uint32 va = startVA + mapped * PAGE_SIZE;
		if (allocate_frame(&frame) != 0 || frame == NULL)
			break;
		if (shr_map_frame(myenv->env_page_directory, frame, va, perms, newTables) != 0)
		{
			free_frame(frame);
			break;
		}
		memset((void*) va, 0, PAGE_SIZE);
		share->framesStorage[mapped] = frame;
	}
	if (mapped != numOfPages)
	{
		shr_rollback(myenv->env_page_directory, startVA, mapped, newTables);
		kfree(share->framesStorage);
		kfree(share);
		free_share_handle(myenv, handle);
		return E_NO_SHARE;
	}

	strncpy(handle->name, shareName, NAMELEN - 1);
	handle->name[NAMELEN - 1] = '\0';
	handle->ID = share->ID;
	share->handle = handle;
	acquire_kspinlock(&(myenv->shareHandles.handleslock));
	{
		LIST_INSERT_TAIL(&(myenv->shareHandles.share_handles_list), handle);
	}
	release_kspinlock(&(myenv->shareHandles.handleslock));

	struct Share* other = NULL;
	int dup = 0;
	acquire_kspinlock(&AllShares.shareslock);
	{
		LIST_FOREACH(other, &AllShares.shares_list, Share)
		{
			if (other->ownerID == ownerID && strcmp(other->name, share->name) == 0)
			{
				dup = 1;
				break;
			}
		}
		if (!dup)
			LIST_INSERT_TAIL(&AllShares.shares_list, share);
	}
	release_kspinlock(&AllShares.shareslock);

	if (dup)
	{
		acquire_kspinlock(&(myenv->shareHandles.handleslock));
		{
			LIST_REMOVE(&(myenv->shareHandles.share_handles_list), handle);
		}
		release_kspinlock(&(myenv->shareHandles.handleslock));
		shr_rollback(myenv->env_page_directory, startVA, numOfPages, newTables);
		kfree(share->framesStorage);
		kfree(share);
		free_share_handle(myenv, handle);
		return E_SHARED_MEM_EXISTS;
	}

	return share->ID;
}

//==============================
// [3] Get Info of Share Object:
//==============================
int get_share_info(int32 ownerID, char* shareName, int *size)
{
	//TODO: [PROJECT'26.IM#6] SHARED MEMORY - [2] get_share_info
	//Your code is here
	//Comment the following line
	//panic("get_share_info() is not implemented yet...!!");

	struct Env* ownerEnv = NULL;
	if (envid2env(ownerID, &ownerEnv, 0) < 0 || ownerEnv == NULL)
		return E_SHARED_MEM_NOT_EXISTS;

	int ID = find_share(ownerID, shareName);
	if (ID == E_SHARED_MEM_NOT_EXISTS)
		return E_SHARED_MEM_NOT_EXISTS;

	int ret = E_SHARED_MEM_NOT_EXISTS;
	struct Share* share = NULL;
	acquire_kspinlock(&AllShares.shareslock);
	{
		LIST_FOREACH(share, &AllShares.shares_list, Share)
		{
			if (share->ID == ID && share->ownerID == ownerID)
			{
				if (size != NULL)
					*size = share->size;
				ret = ID;
				break;
			}
		}
	}
	release_kspinlock(&AllShares.shareslock);
	return ret;
}
//======================
// [4] Get Share Object:
//======================
int get_shared_object(int shareID, void* virtual_address)
{
	//TODO: [PROJECT'26.IM#6] SHARED MEMORY - [6] get_shared_object
	//Your code is here
	//Comment the following line
	//panic("get_shared_object() is not implemented yet...!!");

	struct Env* myenv = get_cpu_proc();

	struct Share* share = NULL;
	struct Share* found = NULL;
	acquire_kspinlock(&AllShares.shareslock);
	{
		LIST_FOREACH(share, &AllShares.shares_list, Share)
		{
			if (share->ID == shareID)
			{
				found = share;
				break;
			}
		}
		if (found != NULL)
			found->references++;
	}
	release_kspinlock(&AllShares.shareslock);

	if (found == NULL)
		return E_SHARED_MEM_NOT_EXISTS;

	uint32 startVA = (uint32) virtual_address;
	uint32 numOfPages = ROUNDUP(found->size, PAGE_SIZE) / PAGE_SIZE;
	int err = 0;
	if (startVA % PAGE_SIZE != 0 || startVA < USER_HEAP_START || startVA >= USER_HEAP_MAX ||
		numOfPages * PAGE_SIZE > USER_HEAP_MAX - startVA)
		err = E_SHARED_MEM_NOT_EXISTS;
	else if (!shr_range_is_unmapped(myenv->env_page_directory, startVA, numOfPages))
		err = E_NO_SHARE;
	if (err != 0)
	{
		acquire_kspinlock(&AllShares.shareslock);
		found->references--;
		release_kspinlock(&AllShares.shareslock);
		return err;
	}

	uint32 perms = PERM_USER | PERM_UHPAGE;
	if (found->isWritable)
		perms |= PERM_WRITEABLE;

	uint32 newTables[SHR_MASK_WORDS];
	memset(newTables, 0, sizeof(newTables));
	uint32 mapped = 0;
	for (; mapped < numOfPages; mapped++)
	{
		if (shr_map_frame(myenv->env_page_directory, found->framesStorage[mapped],
				startVA + mapped * PAGE_SIZE, perms, newTables) != 0)
			break;
	}
	if (mapped != numOfPages)
	{
		shr_rollback(myenv->env_page_directory, startVA, mapped, newTables);
		acquire_kspinlock(&AllShares.shareslock);
		found->references--;
		release_kspinlock(&AllShares.shareslock);
		return E_NO_SHARE;
	}

	return found->ID;
}

//==================================================================================//
//============================== BONUS FUNCTIONS ===================================//
//==================================================================================//
//=========================
// [1] Delete Share Object:
//=========================
//delete the given shared object from the "shares_list"
//it should free its framesStorage and the share object itself
void free_share(struct Share* ptrShare)
{
	//TODO: [PROJECT'26.BONUS#4] EXIT #2 - [4] free_share
	//Your code is here
	//Comment the following line
	panic("free_share() is not implemented yet...!!");
}

//=========================
// [2] Free Share Object:
//=========================
int delete_shared_object(struct Env* e, int shareID, void *startVA)
{
	//TODO: [PROJECT'26.BONUS#4] EXIT #2 - [5] delete_shared_object
	//Your code is here
	//Comment the following line
	panic("delete_shared_object() is not implemented yet...!!");
}
