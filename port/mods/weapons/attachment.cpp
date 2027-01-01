//the secondary weapon's attachment in the loadout editor
//
//the game keeps one for it (the profile's +0x1C0, a word a loadout), sends it and gives it to the
//player (ge_loadout_give), but a loadout's page (7D0000BF) only has an Attachment row for the
//primary (kind 0x19, to page 7D0000C5). here the page gets a seventh row, to a page made here: a
//copy of 7D0000C5's entry with its rows and class. what goes by the page's hash in the game:
//  ge_loadout_slot (80256D80: item, menu, page) answers where a page's pick is kept in the profile,
//  for the pick, the name on the row and the row lit as the page opens: the secondary's here
//  ge_loadout_locks (80256EB0: page, menu) greys out what the gun can't carry, by the primary and on
//  7D0000C5 only: done here for the secondary
//not in the deterministic mode, a movie's menus stay as they were
//the line under the lists is ge_loadout_info's (preview.cpp has that hook). a loadout's page asks it for
//the lit row by its number, 0 to 6, and its seventh is another word of the loadout: AttachmentInfo has
//it ask for the secondary's attachment, and say so for none (the game's text names the primary)
//ge_loadout_pick takes the primary's attachment away when the gun can't carry it. the same for the
//secondary's is secondary_attachment_check, after the pick (weapons.cpp has that hook)
#include "mods/weapons/weapon.h"
#include "mods/mods.h"

namespace ge
{

using namespace weapons;

namespace
{

const uint32_t kPages = 0x805E0590, kPagesRoom = 0, kPagesCount = 8, kPagesData = 0xC;
const uint32_t kPageSize = 0x10, kPageRows = 4, kPageRowCount = 8, kPageClass = 0xC;
const uint32_t kMenuRow = 20, kMenuRowHash = 4, kMenuRowKind = 0xC, kKindItem = 0x00190000, kKindTitle = 0x00A6;
const uint32_t kLoadoutPage = 0x7D0000BF, kPrimaryPage = 0x7D0000C5;
const uint32_t kSecondaryPage = 0x7D000DF7; //modmenu.cpp's own are DF8 up
const uint32_t kTextPrimary = 0x4300F0A0, kTextSecondary = 0x4300F0A1, kTextTitle = 0x4300F0A2, kTextNone = 0x4300F0A3;
const uint32_t kProfiles = 0x805DE788, kProfileSize = 0x590, kSecondaryGun = 0x15C, kSecondaryAttachment = 0x1C0;
const uint32_t kNoAttachment = 0x7D070001;
const uint32_t kMenuPad = 0x1A4, kMenuPage = 0x214, kMenuRows = 0x2C8, kMenuGrey = 0x4C8, kMenuRowCount = 0x7C8, kMostRows = 32;
const uint32_t kMenuLit = 0x220;
const uint32_t kList = 0x80585C80, kListRow = 0x10, kListCount = 0x41, kListAbout = 8; //the items' names and abouts by key
const uint32_t kKindSlot = 0x00A3, kLayoutScript = 8, kSevenSlots = 0x0400295E; //the layout of 7D000082, like the page's own (04002B21, six slots)
const uint32_t kMenuParent = 0x19C, kMenuItem = 0x24DC, kItemLoadout = 8; //the root menu's item: which loadout is edited
const uint32_t kCarries = 0x801691D0; //(weapon's id, attachment) -> the definition's bit for it
const uint32_t kAlloc = 0x803428C0; //(bytes, flags) -> a block of the game's heap

PPCFunc orig_slot = nullptr, orig_locks = nullptr, game_alloc = nullptr, carries = nullptr;
uint32_t g_chars[4]{}; //the texts' characters
bool g_failed = false;

uint32_t Call(const PPCContext& c, PPCFunc fn, uint32_t r3, uint32_t r4)
{
	PPCContext call = c;
	call.r[1] = c.r[1] - 0x40;
	st32(call.r[1], c.r[1]);
	call.r[3] = r3;
	call.r[4] = r4;
	fn(call);
	return call.r[3];
}

uint32_t Alloc(const PPCContext& c, uint32_t bytes)
{
	const uint32_t at = Call(c, game_alloc, bytes, 0);
	return guest_ptr(at) ? at : 0;
}

uint32_t Chars(const PPCContext& c, const char* text)
{
	const uint32_t length = (uint32_t)std::char_traits<char>::length(text), at = Alloc(c, (length + 1) * 2);
	for (uint32_t i = 0; at && i <= length; ++i) st16(at + i * 2, (uint8_t)text[i]);
	return at;
}

uint32_t Loadout(uint32_t menu, uint32_t item)
{
	return kProfiles + ld8(menu + kMenuPad) * kProfileSize + ld32(item + kItemLoadout) * 4;
}

bool Carries(const PPCContext& c, uint32_t key, uint32_t attachment)
{
	const uint32_t count = ld32(kWeapons + 8), rows = ld32(kWeapons + 0xC);
	for (uint32_t i = 0; guest_ptr(rows) && i < count && i < 512; ++i)
		if (ld32(rows + i * kRowSize + kRowKey) == key) return (Call(c, carries, ld32(rows + i * kRowSize + kRowId), attachment) & 0xFF) != 0;
	return false;
}

void Slot(PPCContext& c)
{
	const uint32_t item = c.r[3], menu = c.r[4];
	if (c.r[5] == kSecondaryPage && guest_ptr(item) && guest_ptr(menu)) c.r[3] = Loadout(menu, item) + kSecondaryAttachment;
	else orig_slot(c);
}

void Locks(PPCContext& c)
{
	const uint32_t menu = c.r[4];
	orig_locks(c);
	if (!guest_ptr(menu) || ld32(menu + kMenuPage) != kSecondaryPage) return;
	uint32_t root = menu;
	while (guest_ptr(ld32(root + kMenuParent))) root = ld32(root + kMenuParent);
	const uint32_t item = ld32(root + kMenuItem);
	if (!guest_ptr(item)) return;
	const uint32_t gun = ld32(Loadout(menu, item) + kSecondaryGun), count = ld32(menu + kMenuRowCount);
	for (uint32_t i = 0; i < count && i < kMostRows; ++i)
	{
		const uint32_t row = ld32(menu + kMenuRows + i * 4), attachment = guest_ptr(row) ? ld32(row + kMenuRowHash) : kNoAttachment;
		if (attachment != kNoAttachment) st8(menu + kMenuGrey + i, Carries(c, gun, attachment) ? 0 : 1);
	}
}

uint32_t FindPage(uint32_t hash)
{
	const uint32_t count = ld32(kPages + kPagesCount), data = ld32(kPages + kPagesData);
	for (uint32_t i = 0; guest_ptr(data) && i < count && i < kMostPages; ++i)
		if (ld32(data + i * kPageSize) == hash) return data + i * kPageSize;
	return 0;
}

//a page's rows in a block with room for more
uint32_t CopyRows(const PPCContext& c, uint32_t page, uint32_t more)
{
	const uint32_t rows = ld32(page + kPageRows), count = ld32(page + kPageRowCount);
	if (!guest_ptr(rows) || !count || count > 64) return 0;
	const uint32_t fresh = Alloc(c, (count + more) * kMenuRow);
	for (uint32_t at = 0; fresh && at < count * kMenuRow; at += 4) st32(fresh + at, ld32(rows + at));
	return fresh;
}

bool Build(const PPCContext& c, uint32_t loadout, uint32_t primary)
{
	const char* const texts[] = { "Primary Attachment", "Secondary Attachment", "Choose Secondary Attachment", "Secondary weapon is unmodified." };
	for (int i = 0; i < 4; ++i)
		if (!(g_chars[i] = Chars(c, texts[i]))) return false;
	uint32_t items = ld32(loadout + kPageRowCount);
	const uint32_t choices = ld32(primary + kPageRowCount), count = ld32(kPages + kPagesCount), data = ld32(kPages + kPagesData);
	const uint32_t rows = CopyRows(c, loadout, 2), own = CopyRows(c, primary, 0), pages = Alloc(c, (count + 1) * kPageSize);
	if (!rows || !own || !pages) return false;
	for (uint32_t i = 0; i < items; ++i)
		if (ld32(rows + i * kMenuRow + kMenuRowHash) == kPrimaryPage) st32(rows + i * kMenuRow, kTextPrimary);
	//a slot more, and the layout that draws seven
	uint32_t slot = 0;
	for (uint32_t i = 0; i < items; ++i)
		if (ld32(rows + i * kMenuRow + kMenuRowKind) >> 16 == kKindSlot) slot = i;
	if (!slot) return false;
	for (uint32_t i = items; i > slot; --i)
		for (uint32_t at = 0; at < kMenuRow; at += 4) st32(rows + i * kMenuRow + at, ld32(rows + (i - 1) * kMenuRow + at));
	st32(rows + (slot + 1) * kMenuRow + kMenuRowHash, ld32(rows + slot * kMenuRow + kMenuRowHash) + 1); //the next slot's widget
	st32(rows + kLayoutScript, kSevenSlots);
	++items;
	const uint32_t last = rows + items * kMenuRow;
	st32(last, kTextSecondary);
	st32(last + kMenuRowHash, kSecondaryPage);
	st32(last + 8, 0);
	st32(last + kMenuRowKind, kKindItem);
	st32(last + 0x10, 0);
	for (uint32_t i = 0; i < choices; ++i)
		if (ld32(own + i * kMenuRow + kMenuRowKind) >> 16 == kKindTitle) st32(own + i * kMenuRow, kTextTitle);
	st32(loadout + kPageRows, rows);
	st32(loadout + kPageRowCount, items + 1);
	for (uint32_t at = 0; at < count * kPageSize; at += 4) st32(pages + at, ld32(data + at));
	const uint32_t page = pages + count * kPageSize;
	st32(page, kSecondaryPage);
	st32(page + kPageRows, own);
	st32(page + kPageRowCount, choices);
	st32(page + kPageClass, ld32(primary + kPageClass));
	st32(kPages + kPagesData, pages);
	st32(kPages + kPagesCount, count + 1);
	st32(kPages + kPagesRoom, count + 1);
	return true;
}

} //namespace

AttachmentInfo::AttachmentInfo(uint32_t item, uint32_t menu, uint32_t& key)
{
	if (!orig_slot || !guest_ptr(item) || !guest_ptr(menu)) return;
	const uint32_t page = ld32(menu + kMenuPage), lit = ld32(menu + kMenuLit);
	const uint32_t row = lit < kMostRows ? ld32(menu + kMenuRows + lit * 4) : 0;
	if (page == kLoadoutPage && guest_ptr(row) && ld32(row + kMenuRowHash) == kSecondaryPage) key = ld32(Loadout(menu, item) + kSecondaryAttachment);
	else if (page != kSecondaryPage) return;
	if (key != kNoAttachment) return;
	for (uint32_t i = 0; i < kListCount && !at; ++i)
		if (ld32(kList + i * kListRow) == key) at = kList + i * kListRow + kListAbout;
	if (!at) return;
	was = ld32(at);
	st32(at, kTextNone);
}

AttachmentInfo::~AttachmentInfo()
{
	if (at) st32(at, was);
}

void secondary_attachment_check(const PPCContext& c, uint32_t menu, uint32_t item)
{
	if (!carries) return;
	const uint32_t loadout = Loadout(menu, item), attachment = ld32(loadout + kSecondaryAttachment);
	if (attachment == kNoAttachment || Carries(c, ld32(loadout + kSecondaryGun), attachment)) return;
	st32(loadout + kSecondaryAttachment, kNoAttachment);
}

uint32_t secondary_attachment_text(uint32_t hash)
{
	return hash >= kTextPrimary && hash <= kTextNone ? g_chars[hash - kTextPrimary] : 0;
}

void secondary_attachment_frame(const PPCContext& c)
{
	if (g_failed || !orig_slot || rt_deterministic() || FindPage(kSecondaryPage)) return;
	const uint32_t loadout = FindPage(kLoadoutPage), primary = FindPage(kPrimaryPage);
	if (!loadout || !primary) return;
	g_failed = !Build(c, loadout, primary);
	if (g_failed) rt_log("goldeneye: weapons: the secondary's attachment page couldn't be made");
}

void install_secondary_attachment()
{
	game_alloc = ppc_lookup(kAlloc);
	carries = ppc_lookup(kCarries);
	orig_slot = ppc_hook("ge_loadout_slot", Slot);
	orig_locks = ppc_hook("ge_loadout_locks", Locks);
	if (orig_slot && orig_locks && game_alloc && carries) return;
	orig_slot = nullptr;
	rt_log("goldeneye: ge_loadout_slot or ge_loadout_locks is not hooked in this build, the loadout editor has no secondary attachment");
}

} //namespace ge
