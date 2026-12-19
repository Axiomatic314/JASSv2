/*
	QUERY_FREQ_SIMD.H
	-----------------
	Copyright (c) 2026 Andrew Trotman
	Released under the 2-clause BSD license (See:https://en.wikipedia.org/wiki/BSD_licenses)
*/
/*!
	@file
	@brief Everything necessary to process a query using a histogram of document score frequencies and AVX-512 to find the top-k
	@author Andrew Trotman, Katelyn Harlan
	@copyright 2026 Andrew Trotman
*/
#pragma once
#if defined(__AVX512F__)
#include <immintrin.h>

#include "query_freq.h"

namespace JASS
	{
	/*
		CLASS QUERY_FREQ_SIMD
		---------------------
	*/
	class query_freq_simd : public query_freq
		{
		public:
			/*
				QUERY_FREQ_SIMD::QUERY_FREQ_SIMD()
				----------------------------------
			*/
			/*!
				@brief Constructor
			*/
			query_freq_simd(compress_integer &codex) :
				query_freq(codex)
				{
				/* Nothing */
				}

			/*
				QUERY_FREQ_SIMD::~QUERY_FREQ_SIMD()
				-----------------------------------
			*/
			/*!
				@brief Destructor
			*/
			virtual ~query_freq_simd()
				{
				/* Nothing */
				}

			/*
				QUERY_FREQ_SIMD::INIT()
				-----------------------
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
				query_freq::init(primary_keys, documents, top_k, width);

				/*
					sort() reads whole 64-byte batches, so the last batch can run past the end of the
					accumulators.  Make sure that padding is zero (it is never written to by add_rsv()).
				*/
				::memset(accumulator + documents, 0, 64 * sizeof(*accumulator));
				}

			/*
				QUERY_FREQ_SIMD::SORT()
				-----------------------
			*/
			/*!
				@brief sort this results list before iteration over it.
			*/
			virtual void sort(void)
				{
				if (!sorted)
					{
					sorted = true;
					if (score_freq[0] == documents)
						return;  // all documents scored 0

					//find the top-k lower bound and the positions of the contenders
					ACCUMULATOR_TYPE top_k_lower_bound = 1;
					ACCUMULATOR_TYPE **score_positions[MAX_RSV + 1];
					size_t top_k_contenders = 0;

					ACCUMULATOR_TYPE **where = top_results;
					for (ACCUMULATOR_TYPE current_score = MAX_RSV; current_score > 0; current_score--)
						if (score_freq[current_score] > 0)
							{
							score_positions[current_score] = where;
							where += score_freq[current_score];
							if ((top_k_contenders += score_freq[current_score]) >= top_k)
								{
								top_k_lower_bound = current_score;
								break;
								}
							}

					top_k_contenders = (top_k_contenders < top_k) ? top_k_contenders : top_k;
					needed_for_top_k = top_k - top_k_contenders;

					__m512i lower_bound = _mm512_set1_epi8(top_k_lower_bound - 1);
					__m512i *end = (__m512i *)(accumulator + documents);
				    for (__m512i *batch = (__m512i *)accumulator; batch < end; batch++)
				    	{
				    	uint64_t position;
				        for (__mmask64 ticket = _mm512_cmpgt_epu8_mask(*batch, lower_bound); ticket != 0; ticket ^= (uint64_t)1 << position)
				   			{
				        	position = _tzcnt_u64(ticket);

							ACCUMULATOR_TYPE *current_accumulator = (ACCUMULATOR_TYPE *)batch + position;
				         	*score_positions[*current_accumulator]++ = current_accumulator;
							if (--top_k_contenders <= 0)
								goto done;
							if (score_positions[*current_accumulator] > top_results + top_k - 1)
								{
								__mmask64 prev_ticket = ticket;
								lower_bound = _mm512_set1_epi8(top_k_lower_bound);
								ticket = _mm512_cmpgt_epu8_mask(*batch, lower_bound) & prev_ticket;
								ticket ^= (uint64_t)1 << position;
								}
				         	}
						}
					}
					done:;
				}


			/*
				QUERY_FREQ_SIMD::UNITTEST()
				---------------------------
			*/
			/*!
				@brief Unit test this class
			*/
			static void unittest(void)
				{
				std::vector<std::string> keys = {"one", "two", "three", "four"};
				compress_integer_variable_byte codex;
				query_freq_simd *query_object = new query_freq_simd(codex);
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

				/*
					Check the parser
				*/
				size_t times = 0;
				query_object->parse(std::string("one two three"));
				for (const auto &term : query_object->terms())
					{
					times++;
					if (times == 1)
						JASS_assert(term.token() == "one");
					else if (times == 2)
						JASS_assert(term.token() == "two");
					else if (times == 3)
						JASS_assert(term.token() == "three");
					}

				puts("query_freq_simd::PASSED");
				}
		};
	}
#endif
