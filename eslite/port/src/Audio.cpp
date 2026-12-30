/* Audio.cpp (ES-lite port)
Endless Sky's sounds on the 16 channels of the core's mixer (chip/rtl/audio.sv). The samples come from the card like
pictures (PortStore.h, made by tools/mksound.py), so a sound that is new may start a few pictures late. There is no
music, and no fast versions for the fast-forward. On the PC nothing is heard: the sounds are only counted.
Replaces source/audio/Audio.cpp, Music.cpp and Sound.cpp of Endless Sky v0.11.4 (GPL-3.0-or-later); how loud a sound is,
from which side it comes and when a loop ends is taken from there; this file is under the same licence.
*/

#include "audio/Audio.h"
#include "audio/Music.h"
#include "audio/Sound.h"

#include "Point.h"
#include "PortArt.h"
#include "PortCore.h"
#ifdef ES_HW
#include "PortStore.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

using namespace std;

namespace PortAudio {
	unsigned long plays = 0;
}

namespace {
	struct Voice : public Sound {
		const PortArt::Entry *samples = nullptr;
		bool loop = false;
		// Everybody who wants to play it in this step: the sum of weight and place (QueueEntry of the original).
		bool queued = false;
		uint8_t category = 0;
		// Steps that a sound waits for its samples.
		uint8_t waits = 0;
		float x = 0.f, y = 0.f, weight = 0.f;
	};
	map<string, Voice> sounds;
	constexpr size_t CATEGORIES = static_cast<size_t>(SoundCategory::ALERT) + 1;
	double volumes[CATEGORIES] = {.125, 1., 1., 1., 1., 1., 1., 1., 1., 1., 1., 1.};

#ifdef ES_HW
	constexpr size_t CHANNELS = 16, QUEUE = 64;
	// 22.05 kHz of the mixer's 48 kHz, 12 bits behind the point.
	constexpr uint32_t SPEED = (22050 * 4096 + 24000) / 48000;
	// Endless Sky is quiet, so that many sounds together are not cut off; here there are at most 16.
	constexpr float LOUDER = 2.f;
	constexpr uint8_t PATIENCE = 20;

	struct Channel {
		const Voice *voice = nullptr;
		uint32_t at = 0;
		uint8_t category = 0;
		uint8_t fading = 0;
		// Without the volume settings.
		float left = 0.f, right = 0.f;
		uint32_t written = 0;
	};
	Channel channels[CHANNELS];
	Voice *queue[QUEUE];
	size_t queued = 0;
	double listenerX = 0., listenerY = 0.;
	int paused = 0, pauseChange = 0;

	void Set(size_t channel, uint32_t field, uint32_t value)
	{
		volatile uint32_t *io = reinterpret_cast<volatile uint32_t *>(0xF0000080u);
		while(io[0] >> 16 & 1) {}
		io[0] = channel | field << 4;
		io[1] = value;
	}

	float Setting(uint8_t category)
	{
		return static_cast<float>(volumes[0] * volumes[category]) * LOUDER;
	}

	void ApplyVolume(size_t i)
	{
		Channel &c = channels[i];
		const float v = 256.f * Setting(c.category);
		const uint32_t l = min(256, static_cast<int>(v * c.left + .5f)), r = min(256, static_cast<int>(v * c.right + .5f));
		const uint32_t both = l | r << 16;
		if(both != c.written)
			Set(i, 4, c.written = both);
	}

	// OpenAL's way: 1 / distance, never louder than at the distance 1, and the direction decides about left and right.
	void Move(Channel &c, const Voice &v)
	{
		const float x = v.x / v.weight, y = v.y / v.weight;
		const float gain = min(1.f, sqrtf(v.weight));
		const float side = x / sqrtf(x * x + y * y + 1.f);
		c.left = gain * sqrtf(.5f * (1.f - side));
		c.right = gain * sqrtf(.5f * (1.f + side));
		c.category = v.category;
	}

	void Stop(size_t i)
	{
		Set(i, 5, 0);
		channels[i].voice = nullptr;
	}

	void Add(const Sound *sound, double x, double y, SoundCategory category)
	{
		Voice &v = const_cast<Voice &>(static_cast<const Voice &>(*sound));
		if(!v.samples || !volumes[0])
			return;
		if(!v.queued)
		{
			if(queued == QUEUE)
				return;
			queue[queued++] = &v;
			v.queued = true;
			v.x = v.y = v.weight = 0.f;
		}
		// A distance of 500 counts as 1.
		const float px = static_cast<float>(x) * .002f, py = static_cast<float>(y) * .002f, d = 1.f / (1.f + px * px + py * py);
		v.x += d * px;
		v.y += d * py;
		v.weight += d;
		v.category = static_cast<uint8_t>(category);
	}
#endif
}



void Audio::Init(const vector<filesystem::path> &) {}
void Audio::LoadSounds(const vector<filesystem::path> &) {}
void Audio::CheckReferences(bool) {}
double Audio::GetProgress() { return 1.; }
double Audio::Volume(SoundCategory category) { return volumes[static_cast<size_t>(category)]; }
void Audio::SetVolume(double level, SoundCategory category) { volumes[static_cast<size_t>(category)] = clamp(level, 0., 1.); }



const Sound *Audio::Get(const string &name)
{
	Voice &sound = sounds[name];
	if(sound.Name().empty())
	{
		sound.Load({}, name);
		sound.samples = PortArt::Find("sound:" + name);
		if(!sound.samples)
		{
			sound.samples = PortArt::Find("loop:" + name);
			sound.loop = sound.samples;
		}
	}
	return &sound;
}



void Audio::Update(const Point &listener)
{
#ifdef ES_HW
	listenerX = listener.X();
	listenerY = listener.Y();
#else
	static_cast<void>(listener);
#endif
}



void Audio::Play(const Sound *sound, SoundCategory category)
{
	PortAudio::plays += (sound != nullptr);
#ifdef ES_HW
	if(sound && PortCore::Present())
		Add(sound, 0., 0., category);
#else
	static_cast<void>(category);
#endif
}



void Audio::Play(const Sound *sound, const Point &position, SoundCategory category)
{
	PortAudio::plays += (sound != nullptr);
#ifdef ES_HW
	if(sound && PortCore::Present())
		Add(sound, position.X() - listenerX, position.Y() - listenerY, category);
#else
	static_cast<void>(position);
	static_cast<void>(category);
#endif
}



void Audio::PlayMusic(const string &) {}



void Audio::Pause()
{
#ifdef ES_HW
	++pauseChange;
#endif
}



void Audio::Resume()
{
#ifdef ES_HW
	--pauseChange;
#endif
}



void Audio::Step(bool)
{
#ifdef ES_HW
	if(!PortCore::Present())
		return;
	const uint32_t playing = *reinterpret_cast<volatile uint32_t *>(0xF0000080u);
	static bool told = false;
	if(!told)
	{
		told = true;
		size_t found = 0;
		for(const auto &it : sounds)
			found += (it.second.samples != nullptr);
		printf("SOUND %zu of %zu sounds on the card, volume %d\n", found, sounds.size(), static_cast<int>(volumes[0] * 1000.));
	}

	if(pauseChange)
	{
		const bool was = paused > 0;
		paused = max(0, paused + pauseChange);
		pauseChange = 0;
		// What plays now stands still; new sounds (of the menus) are heard.
		if(was != (paused > 0))
			for(size_t i = 0; i < CHANNELS; ++i)
				if(channels[i].voice)
				{
					Set(i, 3, was ? SPEED : 0);
					if(was)
						channels[i].written = ~0u;
					else
						Set(i, 4, 0);
				}
	}

	for(size_t i = 0; i < CHANNELS; ++i)
	{
		Channel &c = channels[i];
		if(!c.voice)
			continue;
		// It is over, or its samples had to give way to something else. (The mixer still counts the last start as playing.)
		if(!(playing >> 16 & 1) && !(playing >> i & 1))
		{
			c.voice = nullptr;
			continue;
		}
		if(PortStore::Get(c.voice->samples) != c.at)
		{
			Stop(i);
			continue;
		}
		if(c.voice->loop && !c.fading)
		{
			Voice &v = const_cast<Voice &>(*c.voice);
			if(v.queued)
			{
				Move(c, v);
				v.queued = false;
			}
			else if(!paused)
				c.fading = 1;
		}
		else if(c.fading)
		{
			c.left *= .6f;
			c.right *= .6f;
			if(++c.fading > 6)
			{
				Stop(i);
				continue;
			}
		}
		ApplyVolume(i);
	}

	// What is left in the queue is new.
	size_t keep = 0;
	for(size_t q = 0; q < queued; ++q)
	{
		Voice &v = *queue[q];
		if(!v.queued)
			continue;
		const uint32_t at = PortStore::Get(v.samples);
		if(!at)
		{
			// A loop comes again by itself.
			if(!v.loop && ++v.waits < PATIENCE)
				queue[keep++] = &v;
			else
				v.queued = false, v.waits = 0;
			continue;
		}
		v.queued = false;
		v.waits = 0;
		Channel now;
		Move(now, v);
		const float loud = (now.left + now.right) * Setting(now.category);
		size_t best = CHANNELS;
		float quiet = loud;
		for(size_t i = 0; i < CHANNELS; ++i)
		{
			if(!channels[i].voice)
			{
				best = i;
				break;
			}
			const float other = (channels[i].left + channels[i].right) * Setting(channels[i].category);
			if(other < quiet)
			{
				quiet = other;
				best = i;
			}
		}
		if(best == CHANNELS)
			continue;
		now.voice = &v;
		now.at = at;
		now.written = ~0u;
		channels[best] = now;
		Set(best, 5, 0);
		Set(best, 0, at / 4);
		Set(best, 1, (at + v.samples->Bytes()) / 4);
		Set(best, 2, v.loop ? at / 4 : 0);
		Set(best, 3, SPEED);
		ApplyVolume(best);
		Set(best, 5, 1);
		++PortAudio::plays;
	}
	queued = keep;
#endif
}



void Audio::Quit() {}

void Music::Init(const vector<filesystem::path> &) {}
unique_ptr<AudioSupplier> Music::CreateSupplier(const string &, bool) { return nullptr; }

bool Sound::Load(const filesystem::path &, const string &name)
{
	this->name = name;
	return true;
}
const string &Sound::Name() const { return name; }
const vector<AudioSupplier::sample_t> &Sound::Buffer() const { return buffer; }
const vector<AudioSupplier::sample_t> &Sound::Buffer3x() const { return buffer3x; }
bool Sound::IsLooping() const { return isLooped; }
unique_ptr<AudioSupplier> Sound::CreateSupplier() const { return nullptr; }
