#pragma once
#ifndef XPLOTTER_FORMULA_H
#define XPLOTTER_FORMULA_H

// ============================================================================
//  Formula : canal calcule a partir de datarefs.
//
//  Spec d'un canal calcule : "=expression" ou "=nom: expression".
//
//  Operandes : nombres, datarefs (sim/x/y, sim/x/tab[3]), {nom quelconque},
//              constante pi.
//  Operateurs (priorite croissante) :
//      ||   &&   == != < <= > >=   + -   * / %   - ! (unaires)   ^
//  Comme les noms de datarefs contiennent des '/', une division doit etre
//  entouree d'espaces : "a / b" (ou ecrire {a}/{b}).
//  Fonctions : abs sqrt exp log log10 floor ceil round sign
//              sin cos tan asin acos atan atan2(y,x)    (en degres)
//              min(a,b,...) max(a,b,...) clamp(x,lo,hi) if(cond,a,b)
//              deriv(x)      derivee par rapport au temps (unite/s)
//              integ(x)      integrale dans le temps (unite.s)
//              lp(x, tau)    filtre passe-bas, constante de temps tau (s)
//              avg(x, T)     moyenne glissante sur T secondes
//  Le temps est le temps simulateur : rien n'evolue quand le sim est en pause.
// ============================================================================

#include "XPLMDataAccess.h"

#include <memory>
#include <string>
#include <vector>

namespace xplotter {

class Formula {
public:
	Formula();
	~Formula();

	// Analyse l'expression (sans le '=' ni le nom). nullptr si erreur :
	// error = message, errPos = position (caractere) de l'erreur.
	static std::shared_ptr<Formula> parse(const std::string& expr, std::string* error = nullptr,
	                                      int* errPos = nullptr);

	// "=nom: expr" -> (nom, expr) ; "=expr" -> ("", expr). false si pas une formule.
	static bool splitSpec(const std::string& spec, std::string& label, std::string& expr);
	static bool isFormulaSpec(const std::string& spec) { return !spec.empty() && spec[0] == '='; }

	// (Re)cherche les datarefs ; true si tous sont trouves.
	bool resolve();
	bool resolved() const;
	// Datarefs utilises (nom, trouve ?)
	std::vector<std::pair<std::string, bool>> datarefs() const;
	// true si le resultat est logique (comparaison, &&, ||, !)
	bool isBoolean() const;

	// Evalue a l'instant simTime (secondes). Les fonctions temporelles
	// (deriv, integ, lp, avg) avancent seulement si le temps a avance ;
	// un retour en arriere du temps les reinitialise.
	float eval(double simTime);
	void  reset();

private:
	struct Node;
	double evalNode(int i, double dt);

	std::vector<Node> mNodes;
	int    mRoot = -1;
	double mLastTime = -1.0;
	double mNow = 0.0;
	float  mLast = 0.0f;
	bool   mHasLast = false;

	friend class FormulaParser;
};

// Lecture d'un dataref (element index si >= 0). NaN si introuvable.
float readDataref(XPLMDataRef ref, XPLMDataTypeID types, int index);

} // namespace xplotter

#endif // XPLOTTER_FORMULA_H
