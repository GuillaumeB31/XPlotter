#include "Formula.h"
#include "Lang.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>

namespace xplotter {

namespace {

const double kNaN = std::numeric_limits<double>::quiet_NaN();
const double kDeg = 3.14159265358979323846 / 180.0;

enum Op { OpOr, OpAnd, OpEq, OpNe, OpLt, OpLe, OpGt, OpGe, OpAdd, OpSub, OpMul, OpDiv, OpMod, OpPow, OpNeg, OpNot };

enum Fn {
	FnAbs, FnSqrt, FnExp, FnLog, FnLog10, FnFloor, FnCeil, FnRound, FnSign,
	FnSin, FnCos, FnTan, FnAsin, FnAcos, FnAtan, FnAtan2,
	FnMin, FnMax, FnClamp, FnIf,
	FnDeriv, FnInteg, FnLp, FnAvg,
};

struct FnInfo {
	const char* name;
	Fn   fn;
	int  minArgs, maxArgs;   // maxArgs < 0 : illimite
};

const FnInfo kFns[] = {
	{ "abs", FnAbs, 1, 1 },     { "sqrt", FnSqrt, 1, 1 },   { "exp", FnExp, 1, 1 },
	{ "log", FnLog, 1, 1 },     { "log10", FnLog10, 1, 1 }, { "floor", FnFloor, 1, 1 },
	{ "ceil", FnCeil, 1, 1 },   { "round", FnRound, 1, 1 }, { "sign", FnSign, 1, 1 },
	{ "sin", FnSin, 1, 1 },     { "cos", FnCos, 1, 1 },     { "tan", FnTan, 1, 1 },
	{ "asin", FnAsin, 1, 1 },   { "acos", FnAcos, 1, 1 },   { "atan", FnAtan, 1, 1 },
	{ "atan2", FnAtan2, 2, 2 },
	{ "min", FnMin, 1, -1 },    { "max", FnMax, 1, -1 },    { "clamp", FnClamp, 3, 3 },
	{ "if", FnIf, 3, 3 },
	{ "deriv", FnDeriv, 1, 1 }, { "integ", FnInteg, 1, 1 }, { "lp", FnLp, 2, 2 },
	{ "avg", FnAvg, 2, 2 },
};

const FnInfo* findFn(const std::string& n)
{
	for (const FnInfo& f : kFns)
		if (n == f.name)
			return &f;
	return nullptr;
}

std::string trimStr(const std::string& s)
{
	const size_t a = s.find_first_not_of(" \t\r\n");
	if (a == std::string::npos)
		return std::string();
	const size_t b = s.find_last_not_of(" \t\r\n");
	return s.substr(a, b - a + 1);
}

bool isNameChar(char c)
{
	return std::isalnum((unsigned char)c) || c == '_' || c == '/' || c == '.';
}

} // namespace

// ----------------------------------------------------------------------------

float readDataref(XPLMDataRef ref, XPLMDataTypeID types, int index)
{
	const float nan = std::numeric_limits<float>::quiet_NaN();
	if (!ref)
		return nan;
	if (index >= 0) {
		if (types & xplmType_FloatArray) {
			float v = nan;
			return XPLMGetDatavf(ref, &v, index, 1) == 1 ? v : nan;
		}
		if (types & xplmType_IntArray) {
			int v = 0;
			return XPLMGetDatavi(ref, &v, index, 1) == 1 ? (float)v : nan;
		}
		if (types & xplmType_Data) {
			unsigned char b = 0;
			return XPLMGetDatab(ref, &b, index, 1) == 1 ? (float)b : nan;
		}
		return nan;
	}
	if (types & xplmType_Float)
		return XPLMGetDataf(ref);
	if (types & xplmType_Double)
		return (float)XPLMGetDatad(ref);
	if (types & xplmType_Int)
		return (float)XPLMGetDatai(ref);
	// tableau sans indice : premier element
	if (types & xplmType_FloatArray) {
		float v = nan;
		return XPLMGetDatavf(ref, &v, 0, 1) == 1 ? v : nan;
	}
	if (types & xplmType_IntArray) {
		int v = 0;
		return XPLMGetDatavi(ref, &v, 0, 1) == 1 ? (float)v : nan;
	}
	return nan;
}

// ----------------------------------------------------------------------------

struct Formula::Node {
	enum Kind { Num, Ref, Unary, Binary, Func } kind = Num;
	int    op = 0;               // Op ou Fn
	double num = 0.0;
	std::vector<int> args;
	// Ref
	std::string    name;
	int            index = -1;
	XPLMDataRef    ref = nullptr;
	XPLMDataTypeID types = 0;
	// Etat des fonctions temporelles
	bool   init = false;
	double prev = 0.0, acc = 0.0, sum = 0.0;
	std::deque<std::pair<double, double>> window;
};

// ----------------------------------------------------------------------------
//  Analyse (descente recursive)
// ----------------------------------------------------------------------------

class FormulaParser {
public:
	FormulaParser(const std::string& s, Formula& f) : mS(s), mF(f) {}

	bool run(std::string* error, int* errPos)
	{
		skip();
		int root = -1;
		if (mPos >= mS.size())
			fail(tr("Empty expression", "Expression vide"));
		else
			root = parseOr();
		if (root >= 0) {
			skip();
			if (mPos < mS.size())
				fail(tr("Unexpected character", "Caractere inattendu"));
		}
		if (!mErr.empty()) {
			if (error)
				*error = mErr;
			if (errPos)
				*errPos = (int)mErrPos;
			return false;
		}
		mF.mRoot = root;
		return true;
	}

private:
	using Node = Formula::Node;

	bool fail(const char* msg)
	{
		if (mErr.empty()) {
			mErr = msg;
			mErrPos = mPos;
		}
		return false;
	}
	void skip()
	{
		while (mPos < mS.size() && std::isspace((unsigned char)mS[mPos]))
			++mPos;
	}
	bool eat(const char* tok)
	{
		skip();
		const size_t n = std::strlen(tok);
		if (mS.compare(mPos, n, tok) == 0) {
			mPos += n;
			return true;
		}
		return false;
	}
	int add(Node n)
	{
		mF.mNodes.push_back(std::move(n));
		return (int)mF.mNodes.size() - 1;
	}
	int binary(int op, int a, int b)
	{
		if (a < 0 || b < 0)
			return -1;
		Node n;
		n.kind = Node::Binary;
		n.op = op;
		n.args = { a, b };
		return add(std::move(n));
	}

	int parseOr()
	{
		int a = parseAnd();
		while (a >= 0 && eat("||"))
			a = binary(OpOr, a, parseAnd());
		return a;
	}
	int parseAnd()
	{
		int a = parseCmp();
		while (a >= 0 && eat("&&"))
			a = binary(OpAnd, a, parseCmp());
		return a;
	}
	int parseCmp()
	{
		int a = parseAdd();
		while (a >= 0) {
			int op;
			if (eat("=="))      op = OpEq;
			else if (eat("!=")) op = OpNe;
			else if (eat("<=")) op = OpLe;
			else if (eat(">=")) op = OpGe;
			else if (eat("<"))  op = OpLt;
			else if (eat(">"))  op = OpGt;
			else break;
			a = binary(op, a, parseAdd());
		}
		return a;
	}
	int parseAdd()
	{
		int a = parseMul();
		while (a >= 0) {
			skip();
			if (eat("+"))      a = binary(OpAdd, a, parseMul());
			else if (eat("-")) a = binary(OpSub, a, parseMul());
			else break;
		}
		return a;
	}
	int parseMul()
	{
		int a = parseUnary();
		while (a >= 0) {
			if (eat("*"))      a = binary(OpMul, a, parseUnary());
			else if (eat("/")) a = binary(OpDiv, a, parseUnary());
			else if (eat("%")) a = binary(OpMod, a, parseUnary());
			else break;
		}
		return a;
	}
	int parseUnary()
	{
		skip();
		int op = -1;
		if (eat("-"))
			op = OpNeg;
		else if (eat("+"))
			return parseUnary();
		else if (mPos < mS.size() && mS[mPos] == '!' && (mPos + 1 >= mS.size() || mS[mPos + 1] != '='))
			op = (++mPos, OpNot);
		if (op < 0)
			return parsePow();
		const int a = parseUnary();
		if (a < 0)
			return -1;
		Node n;
		n.kind = Node::Unary;
		n.op = op;
		n.args = { a };
		return add(std::move(n));
	}
	int parsePow()
	{
		const int a = parsePrimary();
		if (a >= 0 && eat("^"))
			return binary(OpPow, a, parseUnary());   // associatif a droite, -2^2 = -(2^2)
		return a;
	}

	// "nom" ou "nom[3]" -> noeud Ref
	int makeRef(const std::string& raw)
	{
		Node n;
		n.kind = Node::Ref;
		std::string name = trimStr(raw);
		const size_t open = name.rfind('[');
		if (open != std::string::npos && name.back() == ']') {
			const std::string num = name.substr(open + 1, name.size() - open - 2);
			if (num.empty() || num.find_first_not_of("0123456789") != std::string::npos || num.size() > 9) {
				fail(tr("Invalid array index", "Indice de tableau invalide"));
				return -1;
			}
			n.index = std::atoi(num.c_str());
			name = trimStr(name.substr(0, open));
		}
		if (name.empty()) {
			fail(tr("Empty dataref name", "Nom de dataref vide"));
			return -1;
		}
		n.name = name;
		return add(std::move(n));
	}

	int parsePrimary()
	{
		skip();
		if (mPos >= mS.size()) {
			fail(tr("Operand expected", "Operande attendu"));
			return -1;
		}
		const char c = mS[mPos];
		if (c == '(') {
			++mPos;
			const int a = parseOr();
			if (a >= 0 && !eat(")")) {
				fail(tr("')' expected", "')' attendue"));
				return -1;
			}
			return a;
		}
		if (c == '{') {   // nom de dataref quelconque
			const size_t end = mS.find('}', mPos);
			if (end == std::string::npos) {
				fail(tr("'}' expected", "'}' attendue"));
				return -1;
			}
			const std::string raw = mS.substr(mPos + 1, end - mPos - 1);
			mPos = end + 1;
			return makeRef(raw);
		}
		if (std::isdigit((unsigned char)c) || (c == '.' && mPos + 1 < mS.size() && std::isdigit((unsigned char)mS[mPos + 1]))) {
			char* end = nullptr;
			const double v = std::strtod(mS.c_str() + mPos, &end);
			mPos = end - mS.c_str();
			Node n;
			n.kind = Node::Num;
			n.num = v;
			return add(std::move(n));
		}
		if (std::isalpha((unsigned char)c) || c == '_') {
			const size_t start = mPos;
			while (mPos < mS.size() && isNameChar(mS[mPos]))
				++mPos;
			std::string name = mS.substr(start, mPos - start);
			// '/' ou '.' final : c'est un operateur colle ("a/ b"), pas le nom
			while (!name.empty() && (name.back() == '/' || name.back() == '.')) {
				name.pop_back();
				--mPos;
			}
			skip();
			const bool call = mPos < mS.size() && mS[mPos] == '(' && name.find('/') == std::string::npos;
			if (call)
				return parseCall(name, start);
			if (name == "pi" || name == "PI") {
				Node n;
				n.kind = Node::Num;
				n.num = 3.14159265358979323846;
				return add(std::move(n));
			}
			// indice eventuel colle : "nom[3]"
			if (mPos < mS.size() && mS[mPos] == '[') {
				const size_t end = mS.find(']', mPos);
				if (end == std::string::npos) {
					fail(tr("']' expected", "']' attendu"));
					return -1;
				}
				name += mS.substr(mPos, end - mPos + 1);
				mPos = end + 1;
			}
			return makeRef(name);
		}
		fail(tr("Operand expected", "Operande attendu"));
		return -1;
	}

	int parseCall(const std::string& name, size_t start)
	{
		const FnInfo* fi = findFn(name);
		if (!fi) {
			mPos = start;
			fail(tr("Unknown function", "Fonction inconnue"));
			return -1;
		}
		++mPos;   // '('
		Node n;
		n.kind = Node::Func;
		n.op = fi->fn;
		if (!eat(")")) {
			for (;;) {
				const int a = parseOr();
				if (a < 0)
					return -1;
				n.args.push_back(a);
				if (eat(","))
					continue;
				if (eat(")"))
					break;
				fail(tr("',' or ')' expected", "',' ou ')' attendu"));
				return -1;
			}
		}
		const int na = (int)n.args.size();
		if (na < fi->minArgs || (fi->maxArgs >= 0 && na > fi->maxArgs)) {
			mPos = start;
			fail(tr("Wrong number of arguments", "Nombre d'arguments incorrect"));
			return -1;
		}
		return add(std::move(n));
	}

	const std::string& mS;
	Formula& mF;
	size_t mPos = 0;
	std::string mErr;
	size_t mErrPos = 0;
};

// ----------------------------------------------------------------------------

Formula::Formula() = default;
Formula::~Formula() = default;

std::shared_ptr<Formula> Formula::parse(const std::string& expr, std::string* error, int* errPos)
{
	auto f = std::make_shared<Formula>();
	FormulaParser p(expr, *f);
	if (!p.run(error, errPos))
		return nullptr;
	f->resolve();
	return f;
}

bool Formula::splitSpec(const std::string& spec, std::string& label, std::string& expr)
{
	label.clear();
	expr.clear();
	if (!isFormulaSpec(spec))
		return false;
	const std::string body = spec.substr(1);
	// "nom: expr" (aucun ':' dans la grammaire des expressions ; '{...}' peut en contenir)
	const size_t colon = body.find(':');
	const size_t brace = body.find('{');
	if (colon != std::string::npos && (brace == std::string::npos || colon < brace)) {
		label = trimStr(body.substr(0, colon));
		expr = trimStr(body.substr(colon + 1));
	} else {
		expr = trimStr(body);
	}
	return true;
}

bool Formula::resolve()
{
	bool all = true;
	for (Node& n : mNodes) {
		if (n.kind != Node::Ref || n.ref)
			continue;
		n.ref = XPLMFindDataRef(n.name.c_str());
		if (n.ref)
			n.types = XPLMGetDataRefTypes(n.ref);
		else
			all = false;
	}
	return all;
}

bool Formula::resolved() const
{
	for (const Node& n : mNodes)
		if (n.kind == Node::Ref && !n.ref)
			return false;
	return true;
}

std::vector<std::pair<std::string, bool>> Formula::datarefs() const
{
	std::vector<std::pair<std::string, bool>> out;
	for (const Node& n : mNodes) {
		if (n.kind != Node::Ref)
			continue;
		const std::string s = n.index >= 0 ? n.name + "[" + std::to_string(n.index) + "]" : n.name;
		if (std::none_of(out.begin(), out.end(), [&](const auto& p) { return p.first == s; }))
			out.emplace_back(s, n.ref != nullptr);
	}
	return out;
}

bool Formula::isBoolean() const
{
	if (mRoot < 0)
		return false;
	const Node& n = mNodes[mRoot];
	if (n.kind == Node::Unary)
		return n.op == OpNot;
	return n.kind == Node::Binary && n.op <= OpGe;   // || && == != < <= > >=
}

void Formula::reset()
{
	for (Node& n : mNodes) {
		n.init = false;
		n.prev = n.acc = n.sum = 0.0;
		n.window.clear();
	}
	mLastTime = -1.0;
	mHasLast = false;
}

float Formula::eval(double simTime)
{
	if (mRoot < 0)
		return std::numeric_limits<float>::quiet_NaN();
	if (mLastTime >= 0.0 && simTime < mLastTime)
		reset();                         // retour en arriere (rechargement de situation)
	if (mHasLast && simTime == mLastTime)
		return mLast;                    // sim en pause : rien n'avance
	const double dt = mLastTime >= 0.0 ? simTime - mLastTime : 0.0;
	mLastTime = simTime;
	mNow = simTime;
	const double v = evalNode(mRoot, dt);
	mLast = std::isfinite(v) ? (float)v : std::numeric_limits<float>::quiet_NaN();
	mHasLast = true;
	return mLast;
}

double Formula::evalNode(int i, double dt)
{
	Node& n = mNodes[i];
	switch (n.kind) {
	case Node::Num:
		return n.num;
	case Node::Ref:
		return readDataref(n.ref, n.types, n.index);
	case Node::Unary: {
		const double a = evalNode(n.args[0], dt);
		return n.op == OpNeg ? -a : (std::isnan(a) ? kNaN : (a == 0.0 ? 1.0 : 0.0));
	}
	case Node::Binary: {
		const double a = evalNode(n.args[0], dt);
		const double b = evalNode(n.args[1], dt);
		if (std::isnan(a) || std::isnan(b))
			return kNaN;
		switch (n.op) {
		case OpOr:  return (a != 0.0 || b != 0.0) ? 1.0 : 0.0;
		case OpAnd: return (a != 0.0 && b != 0.0) ? 1.0 : 0.0;
		case OpEq:  return a == b ? 1.0 : 0.0;
		case OpNe:  return a != b ? 1.0 : 0.0;
		case OpLt:  return a < b ? 1.0 : 0.0;
		case OpLe:  return a <= b ? 1.0 : 0.0;
		case OpGt:  return a > b ? 1.0 : 0.0;
		case OpGe:  return a >= b ? 1.0 : 0.0;
		case OpAdd: return a + b;
		case OpSub: return a - b;
		case OpMul: return a * b;
		case OpDiv: return b != 0.0 ? a / b : kNaN;
		case OpMod: return b != 0.0 ? std::fmod(a, b) : kNaN;
		case OpPow: return std::pow(a, b);
		default:    return kNaN;
		}
	}
	case Node::Func:
		break;
	}

	// Fonctions : tous les arguments sont evalues a chaque fois (etat des
	// fonctions temporelles imbriquees toujours a jour, meme dans un if).
	double a[3] = { kNaN, kNaN, kNaN };
	double mn = kNaN, mx = kNaN;
	for (size_t k = 0; k < n.args.size(); ++k) {
		const double v = evalNode(n.args[k], dt);
		if (k < 3)
			a[k] = v;
		// min / max : NaN si un argument est NaN
		if (k == 0 || std::isnan(v) || std::isnan(mn)) {
			mn = (k == 0 || std::isnan(v)) ? v : mn;
			mx = (k == 0 || std::isnan(v)) ? v : mx;
		} else {
			mn = std::min(mn, v);
			mx = std::max(mx, v);
		}
	}
	const double x = a[0];
	switch ((Fn)n.op) {
	case FnAbs:   return std::fabs(x);
	case FnSqrt:  return x >= 0.0 ? std::sqrt(x) : kNaN;
	case FnExp:   return std::exp(x);
	case FnLog:   return x > 0.0 ? std::log(x) : kNaN;
	case FnLog10: return x > 0.0 ? std::log10(x) : kNaN;
	case FnFloor: return std::floor(x);
	case FnCeil:  return std::ceil(x);
	case FnRound: return std::round(x);
	case FnSign:  return std::isnan(x) ? kNaN : (x > 0.0) - (x < 0.0);
	case FnSin:   return std::sin(x * kDeg);
	case FnCos:   return std::cos(x * kDeg);
	case FnTan:   return std::tan(x * kDeg);
	case FnAsin:  return std::asin(x) / kDeg;
	case FnAcos:  return std::acos(x) / kDeg;
	case FnAtan:  return std::atan(x) / kDeg;
	case FnAtan2: return std::atan2(x, a[1]) / kDeg;
	case FnMin:   return mn;
	case FnMax:   return mx;
	case FnClamp: return (std::isnan(x) || std::isnan(a[1]) || std::isnan(a[2])) ? kNaN : std::min(std::max(x, a[1]), a[2]);
	case FnIf:    return std::isnan(x) ? kNaN : (x != 0.0 ? a[1] : a[2]);

	case FnDeriv: {
		if (std::isnan(x))
			return kNaN;
		double r = kNaN;
		if (n.init && dt > 0.0)
			r = (x - n.prev) / dt;
		else if (n.init)
			r = n.acc;                    // meme instant : derniere derivee
		n.init = true;
		n.prev = x;
		if (!std::isnan(r))
			n.acc = r;
		return r;
	}
	case FnInteg: {
		if (std::isnan(x))
			return n.init ? n.acc : kNaN;
		if (n.init)
			n.acc += 0.5 * (x + n.prev) * dt;   // trapezes
		else
			n.acc = 0.0;
		n.init = true;
		n.prev = x;
		return n.acc;
	}
	case FnLp: {
		if (std::isnan(x))
			return n.init ? n.acc : kNaN;
		const double tau = a[1];
		if (!n.init || std::isnan(tau) || tau <= 0.0)
			n.acc = x;
		else
			n.acc += (x - n.acc) * (dt / (tau + dt));
		n.init = true;
		return n.acc;
	}
	case FnAvg: {
		const double span = a[1];
		if (!std::isnan(x)) {
			n.window.emplace_back(mNow, x);
			n.sum += x;
		}
		while (!n.window.empty() && (std::isnan(span) || n.window.front().first < mNow - span)) {
			n.sum -= n.window.front().second;
			n.window.pop_front();
		}
		if (n.window.size() > 100000) {   // garde-fou memoire
			n.sum -= n.window.front().second;
			n.window.pop_front();
		}
		return n.window.empty() ? kNaN : n.sum / (double)n.window.size();
	}
	default:
		return kNaN;
	}
}

} // namespace xplotter
