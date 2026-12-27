// memory.c

#include "stdafx.h"
#include "memory.h"

//*/
/* ★★ 3DS BOOT FIX: do NOT override the host libc's `memset` on 3DS. This file defines a custom
 * `memset` (for the N64 bare-metal build) that, when statically linked, SHADOWS newlib's memset —
 * and libctru's own code calls memset (e.g. `threadCreate` zeroes the new thread's stack/TLS). The
 * resulting interaction HANGS aptInit's APT-event-thread creation pre-main on 3DS (root-caused via
 * gdb-on-Mandarine: every minimal binary with Turok's exact flags/size/stack/heap BOOTS; the only
 * newlib symbol Turok overrides is `memset`, and the hang sits exactly at threadCreate's memset call).
 * On 3DS use newlib's optimised, ABI-correct memset. (PC keeps this one — its system threading uses
 * glibc's internal memset, so the override is harmless there; left unchanged to avoid PC churn.) */
#if !defined(PLATFORM_3DS)
void memset(void *pDest, BYTE Val, int Count)
{
	int i;

	for (i=0; i<Count; i++)
		((BYTE*)pDest)[i] = Val;
}
#endif

/*****************************************************************************
 * Variables
 ****************************************************************************/

t_MemoryPool	_global_pool ;
INT32				_memory_largest ;
void				*_global_pool_address	= NULL,
					*_global_pool_end			= NULL;
int				_global_pool_size			= 0;


int i3D_memoryCheckGlobal()
{
	return i3D_memoryCheck(&_global_pool);
}

/*****************************************************************************
 *
 *		Function Title:	i3D_initMemoryAllocation ()
 *
 *****************************************************************************
 *
 *		Synopsis:		void	i3D_initMemoryAllocation (void)
 *
 *		Description:	Initializes memory allocation list.
 *
 *		Inputs:			None
 *
 *		Outputs:		None
 *
 ****************************************************************************/

void	i3D_initMemoryAllocation (void *pAddress, int Size)
{
	_global_pool_address = pAddress;
	_global_pool_size = Size;
	_global_pool_end = (void*) (((INT32)pAddress) + Size);

	//---	Init. memory allocation lists
	_global_pool.addr = NULL ;
 	_global_pool.size = NULL ;
	_global_pool.free_head = (t_Memory *) pAddress ;
 	_global_pool.free_tail = _global_pool.free_head ;
	_global_pool.free_head->prev = NULL ;
	_global_pool.free_head->next = NULL ;
	_global_pool.free_head->addr = (void *)((int)_global_pool.free_head + sizeof (t_Memory)) ;
	_global_pool.free_head->size = Size - sizeof (t_Memory) ;

 	_global_pool.used_head = NULL ;
}


/*****************************************************************************
 *
 *		Function Title:	i3D_mallocPool ()
 *
 *****************************************************************************
 *
 *		Synopsis:		void	*i3D_mallocPool (t_MemoryPool *pool, int size)
 *
 *		Description:	Allocates memory from the start of memory pool.
 *
 *		Inputs:			t_MemoryPool *pool	- Memory pool to allocate from.
 *						int size			- Number of bytes to allocate.
 *
 *		Outputs:		Address of allocated memory.
 *						NULL = Unable to allocate memory.
 *
 ****************************************************************************/

void	*i3D_mallocPool (t_MemoryPool *pool, int size)
{
	t_Memory	*pointer ;
	t_Memory	*free ;
	t_Memory	*prev ;
	t_Memory	*next ;
	int			total_size ;

	//---	Illegal allocation size ?
	if (size < 0)
	{
		return	NULL ;
	}

	//---	Align size to MEMORY_ALIGN bytes
	size = (size + MEMORY_ALIGN - 1) & ~(MEMORY_ALIGN - 1) ;

	//---	Find free allocation slot
	pointer = pool->free_head ;
	total_size = size + sizeof (t_Memory) ;

	while (pointer)
	{
		if (pointer->size >= total_size)
		{
			//---	Modify previous and next linked elements
			free = (t_Memory *)((int)pointer + total_size) ;
			prev = pointer->prev ;
			next = pointer->next ;

			if (prev)
				prev->next = free ;
			if (next)
				next->prev = free ;

			//---	Modify free entry
			free->prev = prev ;
			free->next = next ;
			free->addr = (void *)((int)free + sizeof (t_Memory)) ;
			free->size = pointer->size - total_size ;

			if (pool->free_head == pointer)
				pool->free_head = free ;
			if (pool->free_tail == pointer)
				pool->free_tail = free ;

			//---	Setup new used entry
			pointer->prev = NULL ;
			pointer->next = pool->used_head ;
#if defined(PLATFORM_3DS)
			// ARM11 (ARMv6K) STRD/LDRD fault on any non-8-aligned address. t_Memory
			// nodes are 16-byte (8-aligned), so GCC -O2 fuses the next(+4)/addr(+8)
			// field stores into a single STRD [pointer+4] -> address is 8k+4 ->
			// data abort on hardware. Break the fusion with a compiler barrier.
			__asm__ __volatile__("" ::: "memory");
#endif
			pointer->addr = (t_Memory *)((int)pointer + sizeof (t_Memory)) ;
			pointer->size = size ;

			if (pool->used_head)
				pool->used_head->prev = pointer ;

			pool->used_head = pointer ;

			return pointer->addr ;
		}

		pointer = pointer->next ;
	}

	return NULL;
}


/*****************************************************************************
 *
 *		Function Title:	i3D_mallocPoolTop ()
 *
 *****************************************************************************
 *
 *		Synopsis:		void	*i3D_mallocPoolTop (t_MemoryPool *pool, int size)
 *
 *		Description:	Allocates memory from the end of memory.
 *
 *		Inputs:			t_MemoryPool *pool	- Memory pool to allocate from.
 *						int size			- Number of bytes to allocate.
 *
 *		Outputs:		Address of allocated memory.
 *						NULL = Unable to allocate memory.
 *
 ****************************************************************************/

void	*i3D_mallocPoolTop (t_MemoryPool *pool, int size)
{
	t_Memory	*pointer ;
	t_Memory	*free ;
	int			total_size ;

	//---	Illegal allocation size ?
	if (size < 0)
		return	NULL ;

	//---	Align size to 4 bytes
	size = (size + MEMORY_ALIGN - 1) & ~(MEMORY_ALIGN - 1) ;

	//---	Find free allocation slot
	pointer = pool->free_tail ;
	total_size = size + sizeof (t_Memory) ;

	while (pointer)
	{
		if (pointer->size >= total_size)
		{
			//---	Modify free entry
			pointer->size -= total_size ;

			//---	Setup new used entry
 			free = (t_Memory *)((int)pointer->addr + pointer->size) ;
			free->prev = NULL ;
			free->next = pool->used_head ;
			free->addr = (t_Memory *)((int)free + sizeof (t_Memory)) ;
			free->size = size ;

			if (pool->used_head)
				pool->used_head->prev = free ;

			pool->used_head = free ;

			return free->addr ;
		}

		pointer = pointer->prev ;
	}

	return NULL ;
}

/*****************************************************************************
 *
 *		Function Title:	i3D_freePool ()
 *
 *****************************************************************************
 *
 *		Synopsis:		int	*i3D_freePool (t_MemoryPool *pool, void *address)
 *
 *		Description:	Free memory.
 *
 *		Inputs:			t_MemoryPool *pool  - Memory pool to deallocate from.
 *						void *address		- Address of memory to deallocate.
 *
 *		Outputs:		Size of memory freed (NULL = error)
 *
 ****************************************************************************/

int		i3D_freePool (t_MemoryPool *pool, void *address)
{
	t_Memory	*pointer ;
	t_Memory	*prev ;
	t_Memory	*next ;
	t_Memory	*free ;
	int			size ;

	if (address == NULL)
	{
		return FALSE ;
	}


	pointer = (t_Memory*)( ((UINT32)address) - sizeof(t_Memory) ) ;

	if (pointer->addr == address)
	{
		size = pointer->size ;

		//---	Remove deallocated memory from used linked list
		prev = pointer->prev ;
		next = pointer->next ;

		if (prev)
			prev->next = next ;
		if (next)
			next->prev = prev ;

		if (pool->used_head == pointer)
			pool->used_head = next ;


		//---	Find position to insert free entry
		free = pool->free_head ;
		prev = NULL ;

		while (free)
		{
			if (free->addr > address)
				break ;

			prev = free ;
			free = free->next ;
		}

		//---	Insert free entry in found position
		if (free == pool->free_head)
		{
			//---	Insert entry at head of list
			pointer->prev = NULL ;
			pointer->next = pool->free_head ;
 			free->prev = pointer ;
			pool->free_head = pointer ;
		}
		else
		{
			if (free == NULL)
			{
				//---	Insert entry at end of list
				prev->next = pointer ;
				pointer->prev = prev ;
				pointer->next = NULL ;
				pool->free_tail = pointer ;
			}
			else
			{
				//---	Insert entry somewhere in the middle of list
				prev->next = pointer ;
				pointer->prev = prev ;
				pointer->next = free ;
				free->prev = pointer ;
			}
		}


		//---	Check if new entry can be combined with previous and next entries
		prev = pointer->prev ;
		next = pointer->next ;

		if (prev)
		{
			if ((int)pointer == ((int)prev->addr + prev->size))
			{
				prev->size += pointer->size + sizeof (t_Memory) ;
				prev->next = next ;

				if (next)
					next->prev = prev ;

				if (pool->free_tail == pointer)
					pool->free_tail = prev ;

				pointer = prev ;

			}
		}

		if (next)
		{
			if ((int)next == ((int)pointer->addr + pointer->size))
			{
				pointer->size += next->size + sizeof (t_Memory) ;

				if (pool->free_tail == next)
					pool->free_tail = pointer ;

				next = next->next ;

				pointer->next = next ;

				if (next)
					next->prev = pointer ;

			}
		}
		else
			pool->free_tail = pointer ;

		return	size ;
	}
	else
	{
	}

	return	FALSE ;
}


/*****************************************************************************
 *
 *		Function Title:	i3D_malloc ()
 *
 *****************************************************************************
 *
 *		Synopsis:		void	*i3D_malloc (int size)
 *
 *		Description:	Allocates memory from the start of memory.
 *
 *		Inputs:			int size		- Number of bytes to allocate.
 *
 *		Outputs:		Address of allocated memory.
 *						NULL = Unable to allocate memory.
 *
 ****************************************************************************/

void	*i3D_malloc (int size)
{
	void *addr = i3D_mallocPool (&_global_pool, size);
	return (addr) ;
}


/*****************************************************************************
 *
 *		Function Title:	i3D_mallocTop ()
 *
 *****************************************************************************
 *
 *		Synopsis:		void	*i3D_mallocTop (int size)
 *
 *		Description:	Allocates memory from the end of memory.
 *
 *		Inputs:			int size		- Number of bytes to allocate.
 *
 *		Outputs:		Address of allocated memory.
 *						NULL = Unable to allocate memory.
 *
 ****************************************************************************/

void	*i3D_mallocTop (int size)
{
				void	*addr ;
				addr = i3D_mallocPoolTop (&_global_pool, size);
	return addr ;
}


/*****************************************************************************
 *
 *		Function Title:	i3D_free ()
 *
 *****************************************************************************
 *
 *		Synopsis:		int	*i3D_free (void *address)
 *
 *		Description:	Free memory.
 *
 *		Inputs:			void *address	- Address of memory to deallocate.
 *
 *		Outputs:		True / False
 *
 ****************************************************************************/

int		i3D_free (void *address)
{
	return (i3D_freePool (&_global_pool, address)) ;
}


/*****************************************************************************
 *
 *		Function Title:	i3D_memoryCheck ()
 *
 *****************************************************************************
 *
 *		Synopsis:		void	i3D_memoryCheck (t_MemoryPool *pool)
 *
 *		Description:	Checks how much memory is free in a given pool
 *
 *		Inputs:			t_MemoryPool	*pool	- Memory pool to check.
 *												  0 = Global pool
 *
 *		Outputs:		Size of free memory
 *
 ****************************************************************************/

int		i3D_memoryCheck (t_MemoryPool *pool)
{
	t_Memory	*pointer ;
	int			size ;
	int			largest ;

	size = 0 ;

	//---	Find free allocation slot
	if (pool == 0)
		pool = &_global_pool ;

	pointer = pool->free_head ;

	largest = 0 ;

	while (pointer)
	{
		if (pointer->size > largest)
			largest = pointer->size ;

		size += pointer->size ;
		pointer = pointer->next ;
	}

	_memory_largest = largest ;

	return size ;
}

void FreeMem(int *pTotal, int *pLargest)
{
	*pTotal = i3D_memoryCheckGlobal();
	*pLargest = _memory_largest;
}


