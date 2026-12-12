#include "mwbase/session.hpp"
#include "mwclass/classes.hpp"

void MWClass::Book::activate(Session& s, int ref)
{
	Ref& r = s.w.refs[ref];
	s.openScreen(SCR_BOOK);
	s.bookRef = ref;
	s.playSound(-1, r.obj && r.obj->scroll ? "scroll" : "Book Open");
}
