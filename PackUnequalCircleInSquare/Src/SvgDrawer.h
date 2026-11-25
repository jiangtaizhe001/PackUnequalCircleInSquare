////////////////////////////////
/// usage : 1.	utility for SVG graph generation.
/// 
/// note  : 1.	
////////////////////////////////

#ifndef CN_HUST_GOAL_SYSTEM_SVG_DRAWER_H
#define CN_HUST_GOAL_SYSTEM_SVG_DRAWER_H


#include <algorithm>
#include <string>
#include <random>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <vector>
#include <array>


namespace goal {

struct RandColor {
	static constexpr auto ColorCodeChar = "0123456789ABCDEF";
	static constexpr int ColorCodeBase = 16;
	static constexpr int ColorCodeLen = 6;

	void next() {
		for (int i = 1; i <= ColorCodeLen; ++i) {
			int c = r() % ColorCodeBase;
			bcolor[i] = ColorCodeChar[c];
			tcolor[i] = ColorCodeChar[(c > (ColorCodeBase / 2)) ? 0 : (ColorCodeBase - 1)]; // (c + ColorCodeBase / 2) % ColorCodeBase
			//scolor[i] = tcolor[i];
		}
	}

	char bcolor[ColorCodeLen + 2] = { '#' }; // background color.
	char tcolor[ColorCodeLen + 2] = { '#' }; // text color.
	//char scolor[ColorCodeLen + 2] = { '#' }; // stroke color.
	char* scolor = tcolor; // stroke color.
	std::mt19937 r = std::mt19937(std::random_device()());
};

template<typename Coord = double>
struct SvgDrawer {
	using Buf = std::ostringstream;

	enum StrokeShape {
		Round, // (||||)
		Flat   // ||||||
	};

	std::string toStr(Coord viewBoxMinX, Coord viewBoxMinY, Coord viewBoxWidth, Coord viewBoxHeight,
		std::string graphWidth = "100%", std::string graphHeight = "100%", // "1080px"
		std::string style = "<style>rect { fill:grey; stroke:black; stroke-width: 1px; } line { stroke:black; stroke-width: 1px; } path { stroke: black; fill:transparent; }</style>") const {
		std::ostringstream out;
		out << "<!DOCTYPE html>\n"
			<< "<html>\n"
			<< "\t<head>\n"
			<< "\t\t<meta charset='utf-8'>\n"
			<< "\t\t<title>Visualization</title>\n"
			<< "\t\t" << style << "\n"
			<< "\t\t<style> #mdbg { position: fixed; font-size: 1vh; border-style: none; bottom: 1vh; left: 1vh; } </style>"
			<< "\t\t<script src='0dbg.js'></script>"
			<< "\t</head>\n"
			<< "\t<body>\n" // style='text-align:center;'
			<< "\t\t<div id='mdbg'></div>"
			<< "\t\t<svg id='v' width='" << graphWidth << "' height='" << graphHeight << "' viewBox='" << viewBoxMinX << " " << viewBoxMinY << " " << viewBoxWidth << " " << viewBoxHeight << "' preserveAspectRatio='none'>\n";
		out << oss.str();
		out << "\t\t</svg>\n"
			<< "\t</body>\n"
			<< "</html>\n";
		return out.str();
	}


	static void pathBegin(std::ostringstream& oss, const std::string& tag = "") {
		oss << "<path " << tag << ((tag.empty()) ? "" : " ") << "d='";
	}
	void pathBegin(const std::string& tag = "") { pathBegin(oss, tag); }
	static void pathBegin(std::ostringstream& oss, Coord x, Coord y, const std::string& tag = "") {
		oss << "<path " << tag << ((tag.empty()) ? "" : " ") << "d='M" << x << " " << y << " ";
	}
	void pathBegin(Coord x, Coord y, const std::string& tag = "") { pathBegin(oss, x, y, tag); }
	static void pathEnd(std::ostringstream& oss, bool closed = false) {
		if (closed) { oss << " z"; }
		oss << "' />\n";
	}
	void pathEnd(bool closed = false) { pathEnd(closed); }
	static void pathMove(std::ostringstream& oss, Coord x, Coord y) {
		oss << "M" << x << " " << y << " ";
		oss << "\n";
	}
	void pathMove(Coord x, Coord y) { pathMove(oss, x, y); }
	static void pathLine(std::ostringstream& oss, Coord x1, Coord y1, Coord x2, Coord y2, bool inPos = false) {
		if (!inPos) { oss << "M" << x1 << " " << y1 << " "; }
		if (x1 == x2) {
			oss << "v" << (y2 - y1);
		} else if (y1 == y2) {
			oss << "h" << (x2 - x1);
		} else {
			oss << "L" << x2 << " " << y2; // OPT[szx][9]: merge parallel segments.
		}
		oss << "\n";
	}
	void pathLine(Coord x1, Coord y1, Coord x2, Coord y2, bool inPos = false) { pathLine(oss, x1, y1, x2, y2, inPos); }
	static void pathArc(std::ostringstream& oss, Coord x1, Coord y1, Coord x2, Coord y2, Coord rx, Coord ry, bool longArc, bool clockwise, double rotation, bool inPos = false) {
		if (!inPos) { oss << "M" << x1 << " " << y1 << " "; }
		oss << "A" << rx << " " << ry // OPT[szx][8]: avoid move to the current position.
			<< " " << rotation << " " << longArc << " " << clockwise << " " << x2 << " " << y2 << "\n";
	}
	void pathArc(Coord x1, Coord y1, Coord x2, Coord y2, Coord rx, Coord ry, bool longArc, bool clockwise, double rotation, bool inPos = false) {
		pathArc(oss, x1, y1, x2, y2, rx, ry, longArc, clockwise, rotation, inPos);
	}
	static void pathCircleM(std::ostringstream& oss, Coord x1, Coord y1, Coord xm, Coord ym, Coord rx, Coord ry, bool longArc, bool clockwise, double rotation, bool inPos = false) {
		pathArc(oss, x1, y1, xm, ym, rx, ry, longArc, clockwise, 0, inPos);
		pathArc(oss, xm, ym, x1, y1, rx, ry, !longArc, clockwise, 0, true);
	}
	void pathCircleM(Coord x1, Coord y1, Coord xm, Coord ym, Coord rx, Coord ry, bool longArc, bool clockwise, double rotation, bool inPos = false) {
		pathCircleM(oss, x1, y1, xm, ym, rx, ry, longArc, clockwise, rotation, inPos);
	}
	static void pathCircleC(std::ostringstream& oss, Coord x1, Coord y1, Coord xc, Coord yc, Coord rx, Coord ry, bool longArc, bool clockwise, double rotation, bool inPos = false) {
		pathCircleM(oss, x1, y1, 2 * xc - x1, 2 * yc - y1, rx, ry, longArc, clockwise, rotation, inPos);
	}
	void pathCircleC(Coord x1, Coord y1, Coord xc, Coord yc, Coord rx, Coord ry, bool longArc, bool clockwise, double rotation, bool inPos = false) {
		pathCircleC(oss, x1, y1, xc, yc, rx, ry, longArc, clockwise, rotation, inPos);
	}
	static void pathRect(std::ostringstream& oss, Coord x, Coord y, Coord w, Coord h) {
		oss << "M" << x << " " << y << " h" << w << " v" << h << " h" << -w << " Z\n"; // OPT[szx][8]: avoid move to the current position.
	}
	void pathRect(Coord x, Coord y, Coord w, Coord h) { pathRect(oss, x, y, w, h); }
	static void pathWideLine(std::ostringstream& oss, Coord x0, Coord y0, Coord x1, Coord y1, Coord w, StrokeShape stroke = StrokeShape::Flat) {
		Coord w2 = w / 2;
		Coord dx = x1 - x0;
		Coord dy = y1 - y0;
		Coord d = hypot(dx, dy);
		Coord sx = w2 * (-dy) / d; // x-shift offset.
		Coord sy = w2 * dx / d; // y-shift offset.

		Coord x00 = x0 + sx;
		Coord y00 = y0 + sy;
		Coord x01 = x0 - sx;
		Coord y01 = y0 - sy;
		Coord x10 = x1 + sx;
		Coord y10 = y1 + sy;
		Coord x11 = x1 - sx;
		Coord y11 = y1 - sy;

		if (stroke == StrokeShape::Flat) {
			pathLine(oss, x00, y00, x01, y01, false);
			pathLine(oss, x01, y01, x11, y11, true);
			pathLine(oss, x11, y11, x10, y10, true);
			pathLine(oss, x10, y10, x00, y00, true);
		} else if (stroke == StrokeShape::Round) {
			pathArc(oss, x00, y00, x01, y01, w2, w2, true, true, 0, false);
			pathLine(oss, x01, y01, x11, y11, true);
			pathArc(oss, x11, y11, x10, y10, w2, w2, true, true, 0, true);
			pathLine(oss, x10, y10, x00, y00, true);
		}
	}
	void pathWideLine(Coord x0, Coord y0, Coord x1, Coord y1, Coord w, StrokeShape stroke = StrokeShape::Flat) {
		pathWideLine(oss, x0, y0, x1, y1, w, stroke);
	}
	static void pathWideArc(std::ostringstream& oss, Coord x0, Coord y0, Coord x1, Coord y1, Coord xc, Coord yc, Coord w, bool clockwise, bool longArc, StrokeShape stroke = StrokeShape::Flat) {
		Coord w2 = w / 2;
		Coord dx0 = x0 - xc;
		Coord dy0 = y0 - yc;
		Coord radius = hypot(dx0, dy0);
		Coord ri = radius - w2;
		Coord ro = radius + w2;

		Coord sx = w2 * dx0 / radius; // x-shift offset.
		Coord sy = w2 * dy0 / radius; // y-shift offset.
		Coord x01 = x0 - sx;
		Coord y01 = y0 - sy;

		Coord dx1 = x1 - xc;
		Coord dy1 = y1 - yc;
		Coord sx1 = (dx1 / radius) * (w / 2); // x-shift offset.
		Coord sy1 = (dy1 / radius) * (w / 2); // y-shift offset.
		Coord x10 = x1 + sx1;
		Coord y10 = y1 + sy1;

		if ((x0 == x1) && (y0 == y1)) { // form a ring in case of overlaped endpoints.
			pathCircleC(oss, x01, y01, xc, yc, ri, ri, longArc, clockwise, 0, false);
			pathCircleC(oss, x10, y10, xc, yc, ro, ro, longArc, !clockwise, 0, false); // FIX[szx][0]: half arc width longer than radius will cause self-intersection!!!
		} else {
			Coord x00 = x0 + sx;
			Coord y00 = y0 + sy;
			Coord x11 = x1 - sx1;
			Coord y11 = y1 - sy1;

			if (stroke == StrokeShape::Flat) {
				pathLine(oss, x00, y00, x01, y01, false);
				pathArc(oss, x01, y01, x11, y11, ri, ri, longArc, clockwise, 0, true);
				pathLine(oss, x11, y11, x10, y10, true);
				pathArc(oss, x10, y10, x00, y00, ro, ro, longArc, !clockwise, 0, true);
			} else if (stroke == StrokeShape::Round) {
				pathArc(oss, x00, y00, x01, y01, w2, w2, true, !clockwise, 0, false);
				pathArc(oss, x01, y01, x11, y11, ri, ri, longArc, clockwise, 0, true);
				pathArc(oss, x11, y11, x10, y10, w2, w2, true, !clockwise, 0, true);
				pathArc(oss, x10, y10, x00, y00, ro, ro, longArc, !clockwise, 0, true);
			}
		}
	}
	void pathWideArc(Coord x0, Coord y0, Coord x1, Coord y1, Coord xc, Coord yc, Coord w, bool clockwise, bool longArc, StrokeShape stroke = StrokeShape::Flat) {
		pathWideArc(oss, x0, y0, x1, y1, xc, yc, w, clockwise, longArc, stroke);
	}

	void line(Coord x1, Coord y1, Coord x2, Coord y2, const std::string& tag = "") {
		oss << "<line " << tag << ((tag.empty()) ? "" : " ") << "x1='" << x1 << "' y1='" << y1 << "' x2='" << x2 << "' y2='" << y2 << "' />\n";
	}
	static void line(std::ostringstream& oss, Coord x1, Coord y1, Coord x2, Coord y2, Coord width, const std::string& tag = "") {
		oss << "<line " << tag << ((tag.empty()) ? "" : " ") << "x1='" << x1 << "' y1='" << y1 << "' x2='" << x2 << "' y2='" << y2 << "' style='stroke-width:" << width << ";' />\n";
	}
	static void line(std::ostringstream& oss, Coord x1, Coord y1, Coord x2, Coord y2, const std::string& tag = "") {
		oss << "<line " << tag << ((tag.empty()) ? "" : " ") << "x1='" << x1 << "' y1='" << y1 << "' x2='" << x2 << "' y2='" << y2 << "' />\n";
	}
	void line(Coord x1, Coord y1, Coord x2, Coord y2, Coord width, const std::string& tag = "") {
		line(oss, x1, y1, x2, y2, width, tag);
	}
	void line(Coord x1, Coord y1, Coord x2, Coord y2, Coord width, std::string scolor, std::string style) { // "stroke-dasharray:12 4".
		oss << "<line x1='" << x1 << "' y1='" << y1 << "' x2='" << x2 << "' y2='" << y2 << "' style='stroke:" << scolor << "; stroke-width:" << width << "; " << style << "' />\n";
	}

	static void arc(std::ostringstream& oss, Coord x1, Coord y1, Coord x2, Coord y2, Coord rx, Coord ry, bool longArc, bool clockwise, double rotation, Coord width, const std::string& tag = "") {
		oss << "<path " << tag << ((tag.empty()) ? "" : " ") << "d='M" << x1 << " " << y1 << " A" << rx << " " << ry
			<< " " << rotation << " " << longArc << " " << clockwise << " " << x2 << " " << y2
			<< "' style='stroke-width:" << width << ";' />\n";
	}
	static void arc(std::ostringstream& oss, Coord x1, Coord y1, Coord x2, Coord y2, Coord rx, Coord ry, bool longArc, bool clockwise, double rotation, const std::string& tag = "") {
		oss << "<path " << tag << ((tag.empty()) ? "" : " ") << "d='M" << x1 << " " << y1 << " A" << rx << " " << ry
			<< " " << rotation << " " << longArc << " " << clockwise << " " << x2 << " " << y2 << "' />\n";
	}
	void arc(Coord x1, Coord y1, Coord x2, Coord y2, Coord rx, Coord ry, bool longArc, bool clockwise, double rotation, Coord width, const std::string& tag = "") {
		arc(oss, x1, y1, x2, y2, rx, ry, longArc, clockwise, rotation, width, tag);
	}


	static void rect(std::ostringstream& oss, Coord x, Coord y, Coord w, Coord h, const std::string& tag = "") {
		oss << "<rect " << tag << ((tag.empty()) ? "" : " ") << "x='" << x << "' y='" << y << "' width='" << w << "' height='" << h << "' />\n";
	}
	void rect(Coord x, Coord y, Coord w, Coord h, const std::string& tag = "") {
		rect(oss, x, y, w, h, tag);
	}
	static void rect(std::ostringstream& oss, Coord x, Coord y, Coord w, Coord h, Coord r, const std::string& tag = "") {
		oss << "<rect " << tag << ((tag.empty()) ? "" : " ") << "x='" << x << "' y='" << y << "' width='" << w << "' height='" << h << "' rx='" << r << "' />\n";
	}
	void rect(Coord x, Coord y, Coord w, Coord h, Coord r, const std::string& tag = "") {
		rect(oss, x, y, w, h, r, tag);
	}
	void rect(Coord x, Coord y, Coord w, Coord h, const std::string& bcolor, const std::string& scolor) {
		oss << "<rect x='" << x << "' y='" << y << "' width='" << w << "' height='" << h << "' style='fill:" << bcolor << "; stroke:" << scolor << "; stroke-width:1' />\n";
	}
	void rect(Coord x, Coord y, Coord w, Coord h, const std::string& bcolor, const std::string& scolor, const std::string& tcolor, const std::string& label) {
		rect(x, y, w, h, bcolor, scolor);
		oss << "<text x='" << x + w / 3 << "' y='" << y + h / 3 << "' text-anchor='middle' alignment-baseline='middle' style='fill:" << tcolor << ";font-size:32px'>" << label << "</text>\n";
	}
	void rectRC(Coord x, Coord y, Coord w, Coord h) {
		rc.next();
		rect(x, y, w, h, rc.bcolor, rc.scolor);
	}
	void rectRC(Coord x, Coord y, Coord w, Coord h, const std::string& label) {
		rc.next();
		rect(x, y, w, h, rc.bcolor, rc.scolor, rc.tcolor, label);
	}

	static void circle(std::ostringstream& oss, Coord x, Coord y, Coord r, const std::string& tag = "") {
		oss << "<circle " << tag << ((tag.empty()) ? "" : " ") << "cx='" << x << "' cy='" << y << "' r='" << r << "' />\n";
	}
	void circle(Coord x, Coord y, Coord r, const std::string& tag = "") {
		circle(oss, x, y, r, tag);
	}
	void circle(Coord x, Coord y, Coord r, const std::string& bcolor, const std::string& scolor) {
		oss << "<circle cx='" << x << "' cy='" << y << "' r='" << r << "' style='fill:" << bcolor << "; stroke:" << scolor << "; stroke-width:1' />\n";
	}

	static void cross(std::ostringstream& oss, Coord x, Coord y, Coord rx, Coord ry, const std::string& tag = "") {
		oss << "<path " << tag << ((tag.empty()) ? "" : " ") << "d='M" << (x - rx) << " " << y << " h" << (2 * rx)
			<< " M" << x << " " << (y - ry) << " v" << (2 * ry) << "' />\n";
	}
	void cross(Coord x, Coord y, Coord rx, Coord ry, const std::string& tag = "") {
		cross(oss, x, y, rx, ry, tag);
	}


	void polygon(const std::vector<std::array<Coord, 2>>& coords, const std::string& tag = "", bool closed = false) {
		pathBegin(tag);
		auto s = coords.begin();
		oss << "M" << (*s)[0] << " " << (*s)[1];
		for (auto d = coords.begin() + 1; d != coords.end(); s = d, ++d) {
			pathLine((*s)[0], (*s)[1], (*s)[1], (*d)[1]); // OPT[szx][9]: merge parallel segments.
		}
		pathEnd(closed);
	}

	std::ostringstream oss;
	RandColor rc;
};

template<typename Coord = double>
struct CanvasDrawer {
	std::string toStr(Coord viewBoxMinX, Coord viewBoxMinY, Coord viewBoxWidth, Coord viewBoxHeight,
		Coord graphWidth = 100, Coord graphHeight = 100, std::string widthUnit = "%", std::string heightUnit = "%",
		std::string style = "") const {
		std::ostringstream out;
		out << "<!DOCTYPE html>\n"
			<< "<html>\n"
			<< "\t<head>\n"
			<< "\t\t<meta charset='utf-8'>\n"
			<< "\t\t<title>Visualization</title>\n"
			<< "\t\t<script type='application/javascript'>\n"
			<< "\t\t\tfunction draw() {\n"
			<< "\t\t\t\tvar canvas = document.getElementById('szx');\n"
			<< "\t\t\t\tif (!canvas.getContext) { return; }\n"
			<< "\t\t\t\tvar ctx = canvas.getContext('2d');\n"
			<< "\t\t\t\tctx.beginPath();\n"
			<< "\t\t\t\tfunction l(x1, y1, x2, y2) { ctx.moveTo(x1, y1); ctx.lineTo(x2, y2); }\n"
			<< "\t\t\t\tfunction r(x, y, w, h) { ctx.rect(x, y, w, h) }\n"
			<< "\t\t\t\tfunction fr(x, y, w, h) { ctx.fillRect(x, y, w, h) }\n";
		//<< "\t\t\t\tctx.fillStyle = 'white';"
		//<< "\t\t\t\tctx.strokeStyle = 'black';"
		//<< "\t\t\t\tctx.lineWidth = 1;";
		out << oss.str();
		out << "\t\t\t\tctx.stroke();\n"
			<< "\t\t\t}\n"
			<< "\t\t</script>\n"
			<< "\t</head>\n"
			<< "\t<body onload='draw();'>\n" // style='text-align:center;'
			<< "\t\t<canvas id='szx' width='" << (graphWidth * scale) << widthUnit << "' height='" << (graphHeight * scale) << heightUnit << "'></canvas>\n"
			<< "\t</body>\n"
			<< "</html>\n";
		return out.str();
	}

	void rect(Coord x, Coord y, Coord w, Coord h) {
		oss << "r(" << (x * scale) << "," << (y * scale) << "," << (w * scale) << "," << (h * scale) << ");\n";
	}
	void line(Coord x1, Coord y1, Coord x2, Coord y2) {
		oss << "l(" << (x1 * scale) << "," << (y1 * scale) << "," << (x2 * scale) << "," << (y2 * scale) << ");\n";
	}

	std::ostringstream oss;
	Coord scale = 2;
};

}


#endif // CN_HUST_GOAL_SYSTEM_SVG_DRAWER_H