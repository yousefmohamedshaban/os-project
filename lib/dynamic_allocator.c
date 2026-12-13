/*
 * dynamic_allocator.c
 *
 *  Created on: Sep 21, 2023
 *      Author: HP
 */

#include <inc/assert.h>
#include <inc/string.h>
#include "../inc/dynamic_allocator.h"

/************************************************************************************/
//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//
//TODO: [PROJECT'26.GM#1] DYNAMIC ALLOCATOR - [0] GIVEN FUNCTIONS

//==================================
// [1] INITIALIZE BUDDY FREE LISTS:
//==================================
void buddy_init()
{
	for (int l = BUDDY_LOWER_LEVEL;
		 l <= BUDDY_UPPER_LEVEL;
		 ++l)
	{
		LIST_INIT(&(freeBlockLists[l]));
	}
}

//====================================
// [2] PRINT SIZE OF FREE LISTS:
//====================================
void PrintFreeBlockLists()
{
	for (int i = BUDDY_LOWER_LEVEL;
		 i <= BUDDY_UPPER_LEVEL;
		 ++i)
	{
		cprintf(
			"Level#%d: %d\n",
			i,
			LIST_SIZE(&freeBlockLists[i]));
	}
}

/************************************************************************************/

//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//

//===========================
// [1] GET BLOCK SIZE:
//===========================
__inline__ uint32 get_block_size(void *va)
{
	if (va == NULL)
		return 0;

	struct BlockMetaData *block =
		(struct BlockMetaData *)
		((uint8 *)va - META_DATA_SIZE);

	if (block->level < BUDDY_LOWER_LEVEL ||
		block->level > BUDDY_UPPER_LEVEL)
	{
		return 0;
	}

	return BLOCK_SIZE((block->level));
}

//===========================
// [2] ALLOCATE BLOCK:
//===========================
void *alloc_block(uint32 requiredSize)
{
	if (requiredSize == 0)
		return NULL;

	uint32 actual_size =
		requiredSize + META_DATA_SIZE;

	if (actual_size < requiredSize)
		return NULL;

	int blocksize =
		BLOCK_SIZE((BUDDY_LOWER_LEVEL));

	int target_level =
		BUDDY_LOWER_LEVEL;

	while (blocksize < actual_size)
	{
		blocksize *= 2;
		target_level++;
	}

	if (target_level > BUDDY_UPPER_LEVEL)
		return NULL;

	int search_level =
		target_level;

	while (search_level <= BUDDY_UPPER_LEVEL &&
		   LIST_SIZE(&freeBlockLists[search_level]) == 0)
	{
		search_level++;
	}

	if (search_level > BUDDY_UPPER_LEVEL)
	{
		void *newSpace =
			create_buddy_space();

		if (newSpace == NULL)
			return NULL;

		search_level =
			BUDDY_UPPER_LEVEL;

		if (LIST_EMPTY(
				&freeBlockLists[search_level]))
		{
			return NULL;
		}
	}

	struct BlockMetaData *block =
		LIST_FIRST(
			&freeBlockLists[search_level]);

	if (block == NULL)
		return NULL;

	LIST_REMOVE(
		&freeBlockLists[search_level],
		block);

	while (search_level > target_level)
	{
		int child_level =
			search_level - 1;

		struct BlockMetaData *buddy =
			(struct BlockMetaData *)
			((uint8 *)block +
			 BLOCK_SIZE((child_level)));

		block->level =
			child_level;

		block->is_free = 1;

		buddy->level =
			child_level;

		buddy->is_free = 1;

		LIST_INSERT_HEAD(
			&freeBlockLists[child_level],
			buddy);

		search_level--;
	}

	block->level =
		target_level;

	block->is_free = 0;

	return (void *)
		((uint8 *)block + META_DATA_SIZE);
}

//===================================================
// [3] FREE BLOCK WITH COALESCING:
//===================================================
void free_block(void *va)
{
	if (va == NULL)
		return;

	struct BlockMetaData *block =
		(struct BlockMetaData *)
		((uint8 *)va - META_DATA_SIZE);

	if (block->level < BUDDY_LOWER_LEVEL ||
		block->level > BUDDY_UPPER_LEVEL)
	{
		return;
	}

	if (block->is_free)
		return;

	int level =
		block->level;

	block->is_free = 1;

	uint32 arenaSize =
		BLOCK_SIZE((BUDDY_UPPER_LEVEL));

	uint8 *arenaStart =
		(uint8 *)ROUNDDOWN(
			(uint32)block,
			arenaSize);

	while (level < BUDDY_UPPER_LEVEL)
	{
		uint32 currentSize =
			BLOCK_SIZE((level));

		uint32 blockOffset =
			(uint32)((uint8 *)block - arenaStart);

		uint32 buddyOffset =
			blockOffset ^ currentSize;

		struct BlockMetaData *buddy =
			(struct BlockMetaData *)
			(arenaStart + buddyOffset);

		if (!buddy->is_free ||
			buddy->level != level)
		{
			break;
		}

		LIST_REMOVE(
			&freeBlockLists[level],
			buddy);

		if ((uint8 *)buddy < (uint8 *)block)
			block = buddy;

		level++;

		block->level = level;
		block->is_free = 1;
	}

	LIST_INSERT_HEAD(
		&freeBlockLists[level],
		block);
}

//=================================================================================//
//============================== BONUS FUNCTION ===================================//
//=================================================================================//

//===========================
// [1] REALLOCATE BLOCK:
//===========================
void *realloc_block(
	void *va,
	uint32 newSize)
{
	if (va == NULL)
		return alloc_block(newSize);

	if (newSize == 0)
	{
		free_block(va);
		return NULL;
	}

	uint32 oldTotalSize =
		get_block_size(va);

	if (oldTotalSize < META_DATA_SIZE)
		return NULL;

	uint32 oldUsableSize =
		oldTotalSize - META_DATA_SIZE;

	uint32 newTotalSize =
		newSize + META_DATA_SIZE;

	if (newTotalSize < newSize)
		return NULL;

	int newLevel =
		BUDDY_LOWER_LEVEL;

	while (newLevel <= BUDDY_UPPER_LEVEL &&
		   BLOCK_SIZE((newLevel)) < newTotalSize)
	{
		newLevel++;
	}

	if (newLevel > BUDDY_UPPER_LEVEL)
		return NULL;

	struct BlockMetaData *oldBlock =
		(struct BlockMetaData *)
		((uint8 *)va - META_DATA_SIZE);

	if (oldBlock->level == newLevel)
		return va;

	void *newVA =
		alloc_block(newSize);

	if (newVA == NULL)
		return NULL;

	uint32 copySize =
		oldUsableSize < newSize ?
		oldUsableSize : newSize;

	memcpy(
		newVA,
		va,
		copySize);

	free_block(va);

	return newVA;
}
