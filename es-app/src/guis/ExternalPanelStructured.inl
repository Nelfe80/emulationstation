// Rendering of optional PanelRichRows metadata. IDs and input stay in ExternalPanelNavigation.
#include "utils/StringUtil.h"
#include <cstdlib>

namespace
{
unsigned int externalPanelAccent(const std::string& rgb, unsigned int fallback)
{
	return rgb.empty() ? fallback : (static_cast<unsigned int>(std::strtoul(rgb.c_str(), nullptr, 16)) << 8) | 0xff;
}

std::shared_ptr<Font> externalPanelFit(const std::shared_ptr<Font>& base, const std::string& text, float width, float height)
{
	const float size = std::max(1.0f, base->sizeText(text).x());
	const float scale = std::min(width / size, height / std::max(1.0f, base->getHeight()));
	return Font::get(std::max(4, int(base->getSize() * scale * .94f)), base->getPath());
}
}

bool ExternalPanelBrowser::drawStructuredCards(float x, float y, float w, float h, float line)
{
	// A trailing undecorated row may hold controller focus before a seat is selected.
	const auto end = std::find_if(mRows.begin(), mRows.end(), [](const Entry& e) { return e.node->visual.kind != "identity"; });
	const int count = int(end - mRows.begin());
	if (count == 0 || (end != mRows.end() && (end + 1 != mRows.end() || end->node->visual.kind != "anchor")))
		return false;
	const auto menu = ThemeData::getMenuTheme();
	const auto nameFont = panelFont(menu->Text.font, .022f);
	const auto small = panelFont(menu->TextSmall.font, .016f);
	const bool grid = mContent->type == "grid" || mContent->type == "carousel";
	const int columns = grid && mContent->type != "carousel" ? mContent->columns : 1;
	const int totalRows = (count + columns - 1) / columns;
	const float gap = std::max(2.0f, line * .13f);
	const float idealH = grid ? line * 4.2f : line * 1.85f;
	const int pageRows = std::max(1, std::min(totalRows, int(h / (idealH + gap))));
	const int first = std::max(0, std::min(mCursor, count-1) / columns - pageRows + 1) * columns;
	const float cw = (w - gap * (columns - 1)) / columns;
	const float ch = std::min(idealH, (h - gap * (pageRows - 1)) / pageRows);
	for (int i = first; i < std::min(count,first + columns * pageRows); ++i)
	{
		const auto& node = *mRows[i].node;
		const auto& v = node.visual;
		const bool selected = mCursor == i && mTabFocus.empty();
		const auto ink = selected ? menu->Text.selectedColor : menu->Text.color;
		const auto surface = selected ? menu->Text.selectorColor : menu->Background.centerColor;
		const float left = x + (i - first) % columns * (cw + gap);
		const float top = y + (i - first) / columns * (ch + gap);
		const float p = std::max(2.0f, line * .18f);
		mBoxes.push_back({left,top,cw,ch,surface | 0xff});
		mBoxes.push_back({left,top,std::max(2.0f,p * .45f),ch,externalPanelAccent(v.accent,menu->Group.color)});
		const auto color = externalPanelAccent(v.accent,menu->Group.color);
		float avatar = std::max(6.0f, std::min(grid ? ch * .41f : ch - p*2, cw * .32f));
		float ax = grid ? left + (cw - avatar)*.5f : left + p;
		float ay = grid ? top + p : top + (ch-avatar)*.5f;
		if (!node.image.empty()) addImage(node.image,ax,ay,avatar,avatar);
		else if (!v.monogram.empty())
		{
			mBoxes.push_back({ax,ay,avatar,avatar,color | 0xff});
			int luminance = (int((color >> 24) & 255)*299 + int((color >> 16) & 255)*587 + int((color >> 8) & 255)*114) / 1000;
			addText(v.monogram,ax,ay,avatar,avatar,externalPanelFit(nameFont,v.monogram,avatar*.7f,avatar*.85f),
				luminance > 150 ? 0x161616ff : 0xffffffff,false,ALIGN_CENTER);
		}
		const float bodyX = grid ? left+p : ax+avatar+p;
		const float bodyW = grid ? cw-2*p : cw-avatar-3*p;
		if (grid)
		{
			addText(v.prefix,left+p,top+p,cw*.34f,line,small,ink);
			addText(node.label,bodyX,ay+avatar,bodyW,line,nameFont,ink,false,ALIGN_CENTER);
			addText(v.caption,bodyX,ay+avatar+line,bodyW,line,small,ink,false,ALIGN_CENTER);
		}
		else
		{
			addText(node.label,bodyX,top,bodyW*.69f,ch*.52f,nameFont,ink);
			std::string caption = v.prefix;
			if (!v.caption.empty()) caption += (caption.empty() ? "" : " · ") + v.caption;
			addText(caption,bodyX,top+ch*.48f,bodyW*.71f,ch*.5f,small,ink);
		}
		if (v.signal >= 0)
		{
			const float step = std::min(line*.15f,cw*.035f), baseY = top+p+line*.59f;
			const float start = left+cw-p-step*4;
			const unsigned int activeColor = v.signal > 2 ? 0x54cf91ff : v.signal > 1 ? 0xeec855ff : 0xed6868ff;
			for (int bar = 0; bar < 4; ++bar)
			{
				float bh = line * (.15f + .12f * bar);
				mBoxes.push_back({start+bar*step,baseY-bh,step*.69f,bh,bar < v.signal ? activeColor : 0x777777b0});
			}
		}
		if (!v.value.empty())
			addText(v.value,left+cw*.58f,top+p+line*.59f,cw*.42f-p,line*.8f,small,ink,false,ALIGN_RIGHT);
	}
	return true;
}

bool ExternalPanelBrowser::drawStructuredTable(float x, float y, float w, float h, float line)
{
	if (mRows.empty()) return false;
	if (mRows.front().node->visual.kind == "identity") return drawStructuredCards(x,y,w,h,line);
	const auto menu = ThemeData::getMenuTheme();
	const auto text = panelFont(menu->Text.font,.022f);
	const auto small = panelFont(menu->TextSmall.font,.016f);
	const float p = std::max(2.0f,line*.17f);
	const auto& first = *mRows.front().node;

	if (mContent->visual.kind == "picker")
	{
		const auto& picker = mContent->visual;
		const float left = x+w*.055f, width = w*.89f;
		const float rowH = std::min(line*1.2f,h*.19f);
		const int capacity = std::max(1,int((h/rowH)-1));
		const auto visible = visibleRows(capacity);
		const float ph = rowH*(1+visible.size()), top = y+std::max(0.0f,(h-ph)*.45f);
		float by = y;
		for (const auto& field : picker.fields)
		{
			if ((by+line <= top || by >= top+ph) && by+line<=y+h)
			{
				const auto muted = (menu->Text.color & 0xffffff00) | 0xa0;
				addText(field.first,x,by,w*.55f,line,small,muted);
				addText(field.second,x+w*.55f,by,w*.45f,line,small,muted,false,ALIGN_RIGHT);
			}
			by+=line;
		}
		mBoxes.push_back({left,top,width,ph,menu->Text.selectorColor|0xff});
		mBoxes.push_back({left+2,top+2,width-4,ph-4,menu->Background.centerColor|0xff});
		addText(Utils::String::toUpper(picker.caption),left+p,top,width-2*p,rowH,text,menu->Title.color,false,ALIGN_CENTER);
		float ry=top+rowH;
		for (int i:visible)
		{
			const auto& row = *mRows[i].node;
			const bool selected = mCursor==i && mTabFocus.empty();
			if (selected) mBoxes.push_back({left+2,ry,width-4,rowH,menu->Text.selectorColor|0xff});
			const auto ink = !row.enabled ? ((menu->Text.color & 0xffffff00)|0x80) : selected ? menu->Text.selectedColor : menu->Text.color;
			addText(row.label,left+p,ry,width*.55f-p,rowH,small,ink);
			if (!row.cells.empty()) addText(row.cells[0],left+width*.55f,ry,width*.45f-p,rowH,small,ink,false,ALIGN_RIGHT);
			ry+=rowH;
		}
		return true;
	}
	if (first.visual.kind=="metrics")
	{
		const auto& v=first.visual;
		float dx=x;
		if (v.indicator)
		{
			const float d=std::max(4.0f,line*.22f);
			mBoxes.push_back({x,y+(line-d)*.5f,d,d,0xe44347ff});
			dx+=d+p;
		}
		addText(Utils::String::toUpper(v.caption),dx,y,w-(dx-x),line,text,menu->Group.color);
		float top=y+line+p;
		const float cardW=(w-p)/2, cardH=std::min(h*.55f,cardW*.68f);
		for(size_t i=0;i<v.fields.size();++i)
		{
			const float left=x+i*(cardW+p);
			auto ink = menu->Background.centerColor;
			const unsigned int face = ((ink>>1) & 0x7f7f7f00) | 0xff;
			mBoxes.push_back({left,top,cardW,cardH,face});
			auto caption = Utils::String::toUpper(v.fields[i].first);
			addText(caption,left+p,top+p,cardW-2*p,line,externalPanelFit(small,caption,cardW-2*p,line),menu->Text.color,false,ALIGN_CENTER);
			float numberH=std::max(1.0f,cardH-line-2*p);
			const auto& value=v.fields[i].second;
			addText(value,left+p,top+line+p,cardW-2*p,numberH,externalPanelFit(text,value,cardW-2*p,numberH),i==0?menu->Title.color:menu->Group.color,false,ALIGN_CENTER);
		}
		if (top+cardH+line <= y+h) addText(first.label,x,top+cardH+p,w,line,text,menu->Text.color);
		return true;
	}
	const bool ranked=first.visual.kind=="ranked";
	const bool banners=std::any_of(mRows.begin(),mRows.end(),[](const Entry& e){return e.node->visual.kind=="banner";});
	if (!ranked && !banners) return false;

	const float rh = ranked ? 1.08f*line : line*2.05f;
	const float header = line*.8f;
	const int reserve = ranked ? std::min(2,int(std::count_if(mRows.begin(),mRows.end(),[](const Entry& e){return !e.node->visual.section.empty();}))) : 0;
	const int capacity=std::max(1,int((h-reserve*header)/rh));
	float ry=y;
	for (int i:visibleRows(capacity))
	{
		const auto& row=*mRows[i].node;
		const auto& v=row.visual;
		if (!v.section.empty() || row.type=="group")
		{
			const auto& section = row.type=="group" ? row.label : v.section;
			addText(Utils::String::toUpper(section),x+p,ry,w-2*p,header,small,menu->Group.color);
			ry+=header;
			if (row.type=="group") continue;
		}
		const bool sel = mCursor==i && mTabFocus.empty();
		const auto ink = sel ? menu->Text.selectedColor : menu->Text.color;
		if (sel) mBoxes.push_back({x,ry,w,rh,menu->Text.selectorColor|0xff});
		if (v.kind=="ranked")
		{
			const float right = std::min(w*.35f, std::max(w*.22f, text->sizeText(v.value).x()+2*p));
			const float lead = w*.19f;
			const float lx = x+p+line*.59f;
			if (v.icon == "trophy")
				addText("\uF091",x+p,ry,line*.62f,rh,small,sel ? ink : menu->Title.color);
			addText(v.prefix,lx,ry,std::max(line*.6f,x+lead-lx),rh,small,ink);
			if (v.trend != 0)
			{
				const float arrowX = lx+small->sizeText(v.prefix).x()+line*.08f;
				const unsigned int color = v.trend>0 ? (sel ? 0xffffffff : 0x3c8cffff) : 0xf5a032ff;
				addText(v.trend>0 ? "▲" : "▼",arrowX,ry,line*.50f,rh,small,color);
			}
			std::string tags;
			if (v.verified) tags = "\uF058 ";
			if (v.pending) tags += "\uF252 ";
			tags += Utils::String::toUpper(v.caption);
			const float tagW = tags.empty() ? 0.f : std::min(w*.27f,small->sizeText(tags).x()+p);
			std::string mark;
			for (const auto& field : v.fields) mark+=field.first+field.second;
			const float markW = mark.empty() ? 0.f : std::min(w*.12f,small->sizeText(mark).x()+p);
			const float nameW = w-lead-right-tagW-markW;
			const float tagX = x+lead+nameW;
			addText(Utils::String::toUpper(row.label),x+lead,ry,nameW-p,rh,text,ink);
			addText(tags,tagX,ry,tagW,rh,small,sel ? ink : menu->Group.color,false,ALIGN_RIGHT);
			const auto valueColor = sel ? ink : externalPanelAccent(v.accent,ink);
			addText(mark,tagX+tagW,ry,markW,rh,small,valueColor,false,ALIGN_RIGHT);
			// ES has one theme face per role. A one-pixel stroke keeps the score bold even on a
			// theme which supplies only a regular font, matching the Windows emphasis.
			const float stroke = std::max(1.f, float(text->getSize())*.038f);
			addText(v.value,x+w-right-stroke,ry,right-p,rh,text,valueColor,false,ALIGN_RIGHT);
			addText(v.value,x+w-right,ry,right-p,rh,text,valueColor,false,ALIGN_RIGHT);
		}
		else
		{
			const float thumb = row.image.empty() ? 0.f : rh-p*2;
			if (thumb>0) addImage(row.image,x+p,ry+p,thumb,thumb);
			const float bodyX = x+p+(thumb>0 ? thumb+p : 0.f);
			float reserveBadge=v.caption.empty()?0:w*.28f;
			addText(row.label,bodyX,ry,x+w-p-reserveBadge-bodyX,line,text,ink);
			addText(v.caption,x+w-reserveBadge,ry,reserveBadge-p,line,small,ink,false,ALIGN_RIGHT);
			addText(v.value,bodyX,ry+line,x+w-p-bodyX,rh-line,small,ink);
		}
		ry+=rh;
	}
	return true;
}
