/*
	QUERY_SIMPLE_HEAP.H
	-------------------
	Copyright (c) 2026 Andrew Trotman
	Released under the 2-clause BSD license (See:https://en.wikipedia.org/wiki/BSD_licenses)
*/
/*!
	@file
	@brief Everything necessary to process a query using an array of accumulators and a heap to find the top-k
	@author Andrew Trotman, Katelyn Harlan
	@copyright 2026 Andrew Trotman
*/
#pragma once

#include <stdint.h>
#include <immintrin.h>

#include "heap.h"
#include "query_simple.h"
#include "pointer_box.h"
#include "top_k_qsort.h"

namespace JASS
	{
	/*
		CLASS QUERY_SIMPLE_HEAP
		-----------------------
	*/
	/*!
		@brief Everything necessary to process a query is encapsulated in an object of this type
	*/
	class query_simple_heap : public query_simple
		{
		protected:
			typedef pointer_box<ACCUMULATOR_TYPE> accumulator_pointer_box;

		protected:
			accumulator_pointer_box accumulator_pointers[MAX_TOP_K];				///< Array of pointers to the top-k accumulators
			heap<accumulator_pointer_box> top_results;								///< The heap of the top-k results
			DOCID_TYPE needed_for_top_k;											///< How many more results are needed before the heap is full

		public:
			/*
				QUERY_SIMPLE_HEAP::QUERY_SIMPLE_HEAP()
				--------------------------------------
			*/
			/*!
				@brief Constructor
			*/
			query_simple_heap(compress_integer &codex) :
				query_simple(codex),
				top_results(accumulator_pointers, top_k)
				{
				rewind();
				}

			/*
				QUERY_SIMPLE_HEAP::~QUERY_SIMPLE_HEAP()
				---------------------------------------
			*/
			/*!
				@brief Destructor
			*/
			virtual ~query_simple_heap()
				{
				/* Nothing */
				}

			/*
				QUERY_SIMPLE_HEAP::INIT()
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
				query::init(primary_keys, documents, top_k);
				::memset(accumulator,0,documents * sizeof(*accumulator));
				top_results.set_top_k(top_k);
				}

			/*
				QUERY_SIMPLE_HEAP::GET_NEXT()
				-----------------------------
			*/
			/*!
				@brief After calling get_first(), return the next result
				@return The next result in the results list, or NULL if at end of list
			*/
			virtual docid_rsv_pair *get_next(void)
				{
				if (next_result_location >= top_k - needed_for_top_k)
					return NULL;

				size_t id = accumulator_pointers[top_k - next_result_location - 1].pointer() - &accumulator[0];
				next_result.document_id = id;
				next_result.primary_key = &((*primary_keys)[id]);
				next_result.rsv = accumulator[id];

				next_result_location++;

				return &next_result;
				}

			/*
				QUERY_SIMPLE_HEAP::REWIND()
				---------------------------
			*/
			/*!
				@brief Clear this object after use and ready for re-use in a new query
			*/
			virtual void rewind(ACCUMULATOR_TYPE smallest_possible_rsv = 0, ACCUMULATOR_TYPE top_k_lower_bound = 1, ACCUMULATOR_TYPE largest_possible_rsv = 0)
				{
				query_simple::rewind(smallest_possible_rsv, top_k_lower_bound, largest_possible_rsv);
				needed_for_top_k = this->top_k;
				}

			/*
				QUERY_SIMPLE_HEAP::SORT()
				-------------------------
			*/
			/*!
				@brief sort this resuls list before iteration over it.
			*/
			virtual void sort(void)
				{
				if (!sorted)
				    {
					ACCUMULATOR_TYPE *end = accumulator + documents;
					ACCUMULATOR_TYPE lower_bound = 0;
					for (ACCUMULATOR_TYPE *current_accumulator = accumulator; current_accumulator < end; current_accumulator++)
					    {
						if (*current_accumulator > lower_bound)
							{
							if (needed_for_top_k > 0)
							    {
								// heap isn't full, so just top it up
								accumulator_pointers[--needed_for_top_k] = current_accumulator;
								if (needed_for_top_k == 0)
								    {
									top_results.make_heap();
									lower_bound = *accumulator_pointers[0];
									}
								}
							else
							    {
								//the heap is already full, so evict the bottom one and add a new one
								top_results.push_back(current_accumulator);
								lower_bound = *accumulator_pointers[0];
								}
							}
						}
					top_k_qsort::sort(accumulator_pointers + needed_for_top_k, top_k - needed_for_top_k, top_k);
					sorted = true;
					}
				}

			/*
				QUERY_SIMPLE_HEAP::UNITTEST()
				-----------------------------
			*/
			/*!
				@brief Unit test this class
			*/
			static void unittest(void)
				{
				std::vector<std::string> keys = {"one", "two", "three", "four"};
				compress_integer_variable_byte codex;
				query_simple_heap *query_object = new query_simple_heap(codex);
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

				puts("query_simple_heap::PASSED");
				}
		};
	}
