// ES-lite port, Stage 3d: pictures from the card (see PortStore.h).
#ifdef ES_HW
#include "PortStore.h"

#include "hwmap.h"

#include <algorithm>
#include <cstdio>
#include <vector>

extern "C" {
#include "fat.h"
extern uint32_t port_heap_end;
}

using namespace std;

namespace PortStore {
	uint32_t loaded = 0, loadedBytes = 0, evicted = 0, errors = 0, inUse = 0;

	namespace {
		using PortArt::Entry;
		constexpr uint32_t NONE = 0xFFFF;
		// A picture in memory. The file's 512-byte head lies just below a multiple of 1024, so the palette is at such a multiple.
		struct Block {
			uint32_t at = 0, end = 0;
			uint32_t used = 0;       // the last list that needs it
			uint16_t entry = NONE;
			bool ready = false;
		};
		constexpr size_t BLOCKS = 512;
		constexpr uint32_t KEEP = 3, STEP = 256 << 10;
		Block blocks[BLOCKS];        // by address
		size_t count = 0;
		vector<uint16_t> blockOf;    // for every entry: number of the block + 1, or 0
		uint32_t bottom = 0, top = 0, frame = KEEP;
		bool active = false;

		// Where the file lies on the card: pieces of sectors that follow each other.
		struct Piece { uint32_t first, sector; };
		vector<Piece> pieces;
		uint32_t fileSectors = 0;

		// Asked for: the number of the entry and the list that asked. The newest first.
		struct Wish { uint16_t entry; uint32_t frame; };
		constexpr size_t WISHES = 64;
		Wish wishes[WISHES];
		size_t wishCount = 0;

		// The running transfer.
		uint32_t loading = NONE, nextSector = 0, nextAddress = 0, left = 0;
		bool running = false;

		Block *Find(uint32_t entry) { return blockOf[entry] ? &blocks[blockOf[entry] - 1] : nullptr; }

		void Renumber(size_t from)
		{
			for(size_t i = from; i < count; ++i)
				blockOf[blocks[i].entry] = static_cast<uint16_t>(i + 1);
		}

		void Remove(size_t first, size_t n)
		{
			if(!n)
				return;
			for(size_t i = first; i < first + n; ++i)
			{
				blockOf[blocks[i].entry] = 0;
				inUse -= blocks[i].end - blocks[i].at;
			}
			evicted += n;
			copy(blocks + first + n, blocks + count, blocks + first);
			count -= n;
			Renumber(first);
		}

		// A place for "size" bytes: a gap, or the row of neighbours that were not used for the longest time. From the top down: the heap
		// grows from below.
		bool Place(uint32_t size, uint32_t entry)
		{
			size_t best = 0, bestCount = 0;
			uint32_t bestAt = 0, bestUsed = ~0u;
			for(size_t i = count + 1; i-- && bestUsed; )
			{
				// Right below block i, in the place of the blocks j to i - 1.
				const uint32_t end = i < count ? blocks[i].at : top;
				if(end < bottom + size)
					break;
				uint32_t used = 0;
				size_t j = i;
				while(j && blocks[j - 1].end > end - size)
				{
					if(frame - blocks[j - 1].used < KEEP || blocks[j - 1].entry == loading)
						break;
					--j;
					used = max(used, blocks[j].used);
				}
				if((j && blocks[j - 1].end > end - size) || used >= bestUsed)
					continue;
				best = j;
				bestCount = i - j;
				bestUsed = used;
				bestAt = end - size;
			}
			if(!bestAt)
				return false;
			Remove(best, bestCount);
			if(count == BLOCKS)
				return false;
			copy_backward(blocks + best, blocks + count, blocks + count + 1);
			Block &b = blocks[best];
			b = Block();
			b.at = bestAt;
			b.end = bestAt + size;
			b.used = frame;
			b.entry = static_cast<uint16_t>(entry);
			++count;
			inUse += size;
			Renumber(best);
			return true;
		}

		// Since when the card does not answer, 0: it does.
		uint32_t silentSince = 0;

		// The next part of the transfer: as far as the sectors follow each other on the card.
		bool Go()
		{
			auto it = upper_bound(pieces.begin(), pieces.end(), nextSector, [](uint32_t s, const Piece &p) { return s < p.first; });
			const uint32_t end = it == pieces.end() ? fileSectors : it->first;
			--it;
			const uint32_t n = min(left, end - nextSector);
			if(sdStart(it->sector + (nextSector - it->first), reinterpret_cast<void *>(nextAddress), n))
				return false;
			running = true;
			nextSector += n;
			nextAddress += n * 512;
			left -= n;
			return true;
		}

		// Once more, with the driver's patience: slower, several times, and a card that has lost its state is started again.
		bool Patient()
		{
			const Block *b = Find(loading);
			const Entry &e = PortArt::First()[loading];
			left = 0;
			const uint32_t all = b ? (b->end - b->at) / 512 : 0;
			for(uint32_t s = 0; s < all; )
			{
				const uint32_t from = e.sector + s;
				if(from >= fileSectors)
					break;
				auto it = upper_bound(pieces.begin(), pieces.end(), from, [](uint32_t s, const Piece &p) { return s < p.first; });
				const uint32_t n = min<uint32_t>({all - s, (it == pieces.end() ? fileSectors : it->first) - from, 64});
				--it;
				const uint32_t before = sd.again;
				const u r = sdRead(it->sector + (from - it->first), reinterpret_cast<void *>(b->at + s * 512), n);
				if(sd.again != before && ++errors < 20)
					printf("STORE the card had to be started again: %s\n", r ? fatText(r) : "it answers");
				if(r)
				{
					silentSince = now() | 1;
					return false;
				}
				s += n;
			}
			silentSince = 0;
			return b;
		}

		// The transfer is over: is it the right picture?
		void Done(bool good)
		{
			Block *b = Find(loading);
			const Entry &e = PortArt::First()[loading];
			loading = NONE;
			if(!b)
				return;
			const volatile uint32_t *head = reinterpret_cast<const volatile uint32_t *>(b->at);
			if(good && head[0] == PortArt::MAGIC && head[1] == e.hash)
			{
				b->ready = true;
				++loaded;
				loadedBytes += b->end - b->at;
				return;
			}
			if(++errors < 20)
				printf("STORE a picture could not be read: %08x (%s)\n", static_cast<unsigned>(e.hash), good ? "wrong contents" : fatText(sd.lastError));
			Remove(b - blocks, 1);
		}
	}



	bool Active() { return active; }



	const char *Trouble()
	{
		if(silentSince && sd.lastError == SD_CRASHED)
			return "THE CARD HAS CRASHED: take it out, wait 5 seconds, put it in again. Nothing is saved until then.";
		return silentSince ? "THE CARD DOES NOT ANSWER: pictures are missing and nothing can be saved. Trying again ..." : nullptr;
	}



	const char *Open(const char *path, uint32_t limit)
	{
		if(!PortArt::Count())
			return "no table of the pictures";
		struct file f;
		if(u r = fatFind(path, &f))
			return fatText(r);
		// Follow the chain of clusters once.
		pieces.clear();
		fileSectors = (f.size + 511) / 512;
		static uint32_t sectorOf[128];
		uint32_t cluster = f.first, have = ~0u;
		for(uint32_t s = 0; s < fileSectors; s += fat.per)
		{
			const uint32_t at = fat.data + (cluster - 2) * fat.per;
			if(pieces.empty() || pieces.back().sector + (s - pieces.back().first) != at)
				pieces.push_back({s, at});
			if(s + fat.per >= fileSectors)
				break;
			if(have != cluster >> 7)
			{
				have = cluster >> 7;
				if(u r = sdRead(fat.fat + have, sectorOf, 1))
					return fatText(r);
			}
			cluster = sectorOf[cluster & 127] & 0x0FFFFFFF;
			if(cluster < 2 || cluster >= fat.clusters + 2)
				return fatText(FAT_BROKEN);
		}
		blockOf.assign(PortArt::Count(), 0);
		uint32_t last = 0;
		for(size_t i = 0; i < PortArt::Count(); ++i)
			last = max(last, PortArt::First()[i].sector + (PortArt::PIXELS + PortArt::First()[i].Bytes() + 511) / 512);
		if(last > fileSectors)
			return "ART.PAK DOES NOT BELONG TO THIS GAME.GAM";
		top = ((limit - 512) & ~1023u) + 512;
		bottom = ((port_heap_end + (1 << 20)) & ~1023u) + 512;
		active = true;
		printf("STORE %u pictures on the card in %u pieces, room for %u KB\n", static_cast<unsigned>(PortArt::Count()),
			static_cast<unsigned>(pieces.size()), static_cast<unsigned>((top - bottom) >> 10));
		return nullptr;
	}



	void Want(const Entry *entry)
	{
		const uint16_t number = static_cast<uint16_t>(entry - PortArt::First());
		if(!active || blockOf[number])
			return;
		size_t i = 0;
		while(i < wishCount && wishes[i].entry != number)
			++i;
		if(i == wishCount && wishCount < WISHES)
			++wishCount;
		i = min(i, WISHES - 1);
		copy_backward(wishes, wishes + i, wishes + i + 1);
		wishes[0] = {number, frame};
	}



	uint32_t Get(const Entry *entry)
	{
		Block *b = Find(static_cast<uint32_t>(entry - PortArt::First()));
		if(b)
		{
			b->used = frame;
			return b->ready ? b->at + PortArt::PIXELS : 0;
		}
		Want(entry);
		return 0;
	}



	void Poll()
	{
		if(!active)
			return;
		if(running)
		{
			if(sdBusy())
				return;
			running = false;
			if(sdEnd())
			{
				Done(Patient());
			}
			else if(!left)
				Done(true);
			else if(!Go())
				Done(Patient());
			if(running)
				return;
		}
		// A card that does not answer is asked once a second, so that the game goes on.
		if(silentSince && now() - silentSince < 1000000)
			return;
		while(wishCount)
		{
			// The smallest first: shots and ships must not wait for a rock with all the pictures of its turn.
			size_t best = 0;
			for(size_t i = 1; i < wishCount; ++i)
				if(PortArt::First()[wishes[i].entry].Bytes() < PortArt::First()[wishes[best].entry].Bytes())
					best = i;
			const Wish wish = wishes[best];
			copy(wishes + best + 1, wishes + wishCount, wishes + best);
			--wishCount;
			// Nobody has asked again for a second: not needed any more.
			if(blockOf[wish.entry] || frame - wish.frame > 30)
				continue;
			const Entry &e = PortArt::First()[wish.entry];
			const uint32_t bytes = PortArt::PIXELS + e.Bytes();
			if(!Place((bytes + 1023) & ~1023u, wish.entry))
				continue;
			loading = wish.entry;
			nextSector = e.sector;
			nextAddress = Find(loading)->at;
			left = (bytes + 511) / 512;
			if(!Go())
				Done(Patient());
			return;
		}
	}



	void Settle()
	{
		while(running)
		{
			const size_t before = wishCount;
			// Without starting the next one.
			wishCount = 0;
			Poll();
			wishCount = before;
		}
	}



	void Frame()
	{
		++frame;
		// The heap comes near: move the border before it is urgent.
		if(active && port_heap_end + STEP > bottom)
			GiveWay(port_heap_end + STEP);
	}



	bool GiveWay(uint32_t end)
	{
		if(!active)
			return end <= HW_LOG;
		if(end <= bottom)
			return true;
		const uint32_t want = ((end + STEP) & ~1023u) + 512;
		if(want + (1 << 20) > top)
			return end <= bottom;
		Settle();
		size_t n = 0;
		while(n < count && blocks[n].at < want)
			++n;
		// The blitter may still read one of them.
		while(n && IO(4) & 1) {}
		Remove(0, n);
		bottom = want;
		return true;
	}
}
#endif
