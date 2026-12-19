/*
	QUERY_SIMPLE_SIMD.H
	-------------------
	Copyright (c) 2026 Andrew Trotman
	Released under the 2-clause BSD license (See:https://en.wikipedia.org/wiki/BSD_licenses)
*/
/*!
	@file
	@brief Everything necessary to process a query using an array of accumulators, a heap, and AVX-512 to find the top-k
	@author Andrew Trotman, Katelyn Harlan
	@copyright 2026 Andrew Trotman
*/
#pragma once

#if defined(__AVX512F__)

#include <stdint.h>
#include <immintrin.h>

#include "query_simple_heap.h"

namespace JASS
	{
	/*
		CLASS QUERY_SIMPLE_SIMD
		-----------------------
	*/
	/*!
		@brief Everything necessary to process a query is encapsulated in an object of this type
	*/
	class query_simple_simd : public query_simple_heap
		{
		public:
			/*
				QUERY_SIMPLE_SIMD::QUERY_SIMPLE_SIMD()
				--------------------------------------
			*/
			/*!
				@brief Constructor
			*/
			query_simple_simd(compress_integer &codex) :
				query_simple_heap(codex)
				{
				/* Nothing */
				}

			/*
				QUERY_SIMPLE_SIMD::~QUERY_SIMPLE_SIMD()
				---------------------------------------
			*/
			/*!
				@brief Destructor
			*/
			virtual ~query_simple_simd()
				{
				/* Nothing */
				}

			/*
				QUERY_SIMPLE_SIMD::INIT()
				-------------------------
			*/
			/*!
				@brief Initialise the object. MUST be called before first use.
				@param primary_keys [in] Vector of the document primary keys used to convert from internal document ids to external primary keys.
				@param documents [in] The number of documents in the collection.
				@param top_k [in]	The top-k documents to return from the query once executed.
				@param width [in] Not used
			*/
			virtual void init(const std::vector<std::string> &primary_keys, DOCID_TYPE documents = 1024, DOCID_TYPE top_k = 10, size_t width = 7)
				{
				query_simple_heap::init(primary_keys, documents, top_k, width);

				/*
					sort() reads whole 64-byte batches, so the last batch can run past the end of the
					accumulators.  Make sure that padding is zero (it is never written to by add_rsv()).
				*/
				::memset(accumulator + documents, 0, 64 * sizeof(*accumulator));
				}

			/*
				QUERY_SIMPLE_SIMD::SORT()
				-------------------------
			*/
			/*!
				@brief sort this resuls list before iteration over it.
			*/
			virtual void sort(void)
				{
				if (!sorted)
				    {
					__m512i lower_bound = _mm512_set1_epi8(0);
					__m512i *end = (__m512i *)(accumulator + documents);
					for (__m512i *batch = (__m512i *)accumulator; batch < end; batch++)
					    {
						uint64_t position;
						for (__mmask64 ticket = _mm512_cmpgt_epu8_mask(*batch, lower_bound); ticket != 0; ticket ^= (uint64_t)1 << position)
						    {
							position = _tzcnt_u64(ticket);

							ACCUMULATOR_TYPE *current_accumulator = (ACCUMULATOR_TYPE *) batch + position;
							if (needed_for_top_k > 0)
							    {
								// heap isn't full, so just top it up
								accumulator_pointers[--needed_for_top_k] = current_accumulator;
								if (needed_for_top_k == 0)
								    {
									top_results.make_heap();
									lower_bound = _mm512_set1_epi8(*accumulator_pointers[0]);
									}
								}
							else
							    {
								//the heap is already full, so evict the bottom one and add a new one
								top_results.push_back(current_accumulator);
								lower_bound = _mm512_set1_epi8(*accumulator_pointers[0]);
								}
							}
						}
					top_k_qsort::sort(accumulator_pointers + needed_for_top_k, top_k - needed_for_top_k, top_k);
					sorted = true;
					}
				}

			/*
				QUERY_SIMPLE_SIMD::UNITTEST()
				-----------------------------
			*/
			/*!
				@brief Unit test this class
			*/
			static void unittest(void)
				{
				std::vector<std::string> keys = {"one", "two", "three", "four"};
				compress_integer_variable_byte codex;
				query_simple_simd *query_object = new query_simple_simd(codex);
				query_object->init(keys, 1024, 2);
				std::ostringstream string;

				/*
					Check the rsv stuff
				*/
				query_object->add_rsv(2, 10);
				query_object->add_rsv(3, 20);
				query_object->add_rsv(2, 2);
				query_object->add_rsv(1, 1);
				query_object->add_rsv(1, 14);

				for (docid_rsv_pair *rsv = query_object->get_first(); rsv != NULL; rsv = query_object->get_next())
					string << "<" << rsv->document_id << "," << (uint32_t)rsv->rsv << ">";
				JASS_assert(string.str() == "<3,20><1,15>");

				puts("query_simple_simd::PASSED");
				}
		};
	}
#endif
