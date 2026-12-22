// The line icons of the buttons, drawn as paths so they take each theme's colour and stay sharp at any scale.
#include "app.h"

// on a 24 x 24 grid: M x y (move), L x y (line), C (cubic, three points), Z (close), O x y r (circle)
static const char* pathOf(Icon icon) {
    switch (icon) {
    case Icon::Home:      return "M4 11 L12 4 L20 11 M6 10 L6 20 L18 20 L18 10";
    case Icon::Select:    return "M5 3 L18 11 L12 12.5 L9 18 Z";
    case Icon::Highlight: return "M9 14 L17 5 L20 8 L11 16 L8 16 Z M5 20 L19 20";
    case Icon::Draw:      return "M4 20 C7 12 10 22 13 15 C16 8 17 11 20 6";
    case Icon::Text:      return "M5 6 L5 4 L19 4 L19 6 M12 4 L12 20 M9 20 L15 20";
    case Icon::Erase:     return "M4 15 L13 6 L20 13 L14 19 L8 19 Z M9 10 L16 17";
    case Icon::Picture:   return "M4 5 L20 5 L20 19 L4 19 Z M4 16 L9 11 L15 17 M15 9 L15.2 9";
    case Icon::Sign:      return "M4 16 C7 8 11 3 11 7 C11 11 6 17 9 17 C11 17 13 11 14 13 C15 15 14 17 16 17 C18 17 18 15 20 15 M4 21 L20 21";
    case Icon::Pages:     return "M7 3 L17 3 L17 16 L7 16 Z M4 7 L4 21 L15 21";
    case Icon::Contents:  return "M8 6 L20 6 M8 12 L20 12 M8 18 L20 18 M4 6 L4.2 6 M4 12 L4.2 12 M4 18 L4.2 18";
    case Icon::Bookmark:  return "M7 3 L17 3 L17 21 L12 17 L7 21 Z";
    case Icon::Find:      return "O11 11 7 M16 16 L21 21";
    case Icon::Undo:      return "M9 7 L4 12 L9 17 M4 12 L14 12 C18 12 20 15 20 18";
    case Icon::Redo:      return "M15 7 L20 12 L15 17 M20 12 L10 12 C6 12 4 15 4 18";
    case Icon::Up:        return "M6 15 L12 9 L18 15";
    case Icon::Down:      return "M6 9 L12 15 L18 9";
    case Icon::Plus:      return "M12 5 L12 19 M5 12 L19 12";
    case Icon::Minus:     return "M5 12 L19 12";
    case Icon::Copy:      return "M8 8 L20 8 L20 20 L8 20 Z M4 16 L4 4 L16 4";
    case Icon::Trash:     return "M5 7 L19 7 M9 7 L9 4 L15 4 L15 7 M7 7 L8 20 L16 20 L17 7";
    case Icon::Full:      return "M4 9 L4 4 L9 4 M15 4 L20 4 L20 9 M20 15 L20 20 L15 20 M9 20 L4 20 L4 15";
    }
    return "";
}

void Window::paintIcon(Icon icon, const Box& b, uint32_t color) {
    constexpr float SIZE = 19;
    static ID2D1StrokeStyle* round = [] {
        ID2D1StrokeStyle* s = nullptr;
        auto p = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
        d2dFactory()->CreateStrokeStyle(p, nullptr, 0, &s);
        return s;
    }();
    float k = SIZE / 24, left = (b.left + b.right - SIZE) / 2, top = (b.top + b.bottom - SIZE) / 2;
    brush->SetColor(ColorF(color));

    const char* at = pathOf(icon);
    auto number = [&] { char* end; float v = std::strtof(at, &end); at = end; return v; };
    auto point = [&] { float x = number(), y = number(); return D2D1::Point2F(left + x * k, top + y * k); };

    Com<ID2D1PathGeometry> path;
    Com<ID2D1GeometrySink> sink;
    if (FAILED(d2dFactory()->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
    bool open = false;
    auto finish = [&](D2D1_FIGURE_END end) { if (open) sink->EndFigure(end); open = false; };
    while (*at) {
        char command = *at++;
        if (command == 'M') { finish(D2D1_FIGURE_END_OPEN); sink->BeginFigure(point(), D2D1_FIGURE_BEGIN_HOLLOW); open = true; }
        else if (command == 'L') sink->AddLine(point());
        else if (command == 'C') { auto a = point(), c = point(), end = point(); sink->AddBezier(D2D1::BezierSegment(a, c, end)); }
        else if (command == 'Z') finish(D2D1_FIGURE_END_CLOSED);
        else if (command == 'O') { auto c = point(); float r = number() * k; rt->DrawEllipse(D2D1::Ellipse(c, r, r), brush, 1.5f); }
    }
    finish(D2D1_FIGURE_END_OPEN);
    sink->Close();
    rt->DrawGeometry(path, brush, 1.5f, round);
}

void Window::iconButton(const Box& b, Icon icon, int flags, std::function<void()> action, const std::wstring& tipText) {
    paintIcon(icon, b, button(b, L"", flags, std::move(action), tipText));
}
