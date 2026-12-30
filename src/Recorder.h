#pragma once
#ifndef XPLOTTER_RECORDER_H
#define XPLOTTER_RECORDER_H

// ============================================================================
//  Recorder : enregistrement temporel de datarefs.
//
//  Tous les canaux sont echantillonnes au meme instant (une base de temps
//  commune), dans des buffers circulaires de capacite fixe. Le temps est le
//  temps simulateur (sim/time/total_running_time_sec) : rien n'est
//  enregistre quand le simulateur est en pause.
// ============================================================================

#include "XPLMDataAccess.h"
#include "Formula.h"

#include <memory>

#include <string>
#include <vector>

namespace xplotter {

struct Channel {
	std::string   spec;            // tel que saisi : "nom", "nom[i]" ou "=formule"
	std::string   name;            // nom du dataref (formule : son nom affiche, sinon l'expression)
	int           index = -1;      // element de tableau, -1 sinon
	XPLMDataRef   ref = nullptr;
	XPLMDataTypeID types = 0;
	bool          digital = false; // trace logique (0/1) dans le panneau "Logique"
	bool          visible = true;
	int           panel = 0;       // panneau analogique (0..kMaxPanels-1)
	float         color[3] = { 1, 1, 1 };
	float         last = 0.0f;     // derniere valeur lue
	std::vector<float> values;     // buffer circulaire (NaN = pas de donnee)
	std::shared_ptr<Formula> formula;   // canal calcule (spec "=...")
	std::string   label;           // nom donne a un canal calcule ("" sinon)

	float read() const;
	bool  resolve();               // (re)cherche le dataref ; true si trouve
	bool  found() const { return formula ? formula->resolved() : ref != nullptr; }
	// Nom court pour l'affichage
	std::string displayName() const;
};

class Recorder {
public:
	static constexpr int kCapacity = 60 * 60 * 10;   // 10 min a 60 Hz
	static constexpr int kMaxPanels = 8;

	Recorder();

	// Ajoute un canal ("sim/.../x" ou "sim/.../tab[3]"). Retourne l'indice,
	// ou -1 (message dans error). Un canal deja present n'est pas duplique.
	// Canal calcule : "=expression" ou "=nom: expression" (voir Formula.h).
	int  addChannel(const std::string& spec, std::string* error = nullptr);
	// Remplace la formule du canal i (meme couleur, meme graphe, donnees effacees)
	bool replaceFormula(int i, const std::string& spec, std::string* error = nullptr);
	void removeChannel(int i);
	// Supprime tous les elements "name[i]" d'un meme tableau ; retourne le nombre
	int  removeArrayChannels(const std::string& name);

	// Plages d'elements de tableau : "nom[a-b]" (a a b inclus) ou "nom[*]"
	// (tous les elements) sont developpes en "nom[a]", "nom[a+1]"...
	// Toute autre forme est renvoyee telle quelle. Au plus kMaxExpand
	// elements ; au-dela la liste est tronquee et error explique pourquoi.
	// Retourne false (error renseigne) si la plage est inutilisable.
	static constexpr int kMaxExpand = 64;
	static bool expandSpec(const std::string& spec, std::vector<std::string>& out, std::string* error = nullptr);

	// Nombre d'elements d'un dataref tableau (0 si pas un tableau)
	static int arraySize(XPLMDataRef ref, XPLMDataTypeID types);
	static bool isArrayType(XPLMDataTypeID types);
	void removeAllChannels();
	void clearData();

	// A appeler a chaque frame (boucle de vol). Echantillonne si la periode
	// est ecoulee, si l'enregistrement est actif et si le sim avance.
	void tick();

	bool  recording = true;
	float periodMs = 0.0f;   // 0 = chaque frame

	int    channelCount() const { return (int)mChannels.size(); }
	Channel&       channel(int i) { return mChannels[i]; }
	const Channel& channel(int i) const { return mChannels[i]; }

	// Acces au buffer de temps (secondes depuis le debut de l'enregistrement)
	int   size() const { return mSize; }
	int   capacity() const { return kCapacity; }
	// k = 0 : echantillon le plus ancien ... size()-1 : le plus recent
	int   ringIndex(int k) const { return (mHead - mSize + k + kCapacity) % kCapacity; }
	float time(int k) const { return mTimes[ringIndex(k)]; }
	float value(const Channel& c, int k) const { return c.values[ringIndex(k)]; }
	float lastTime() const { return mSize ? time(mSize - 1) : 0.0f; }
	float firstTime() const { return mSize ? time(0) : 0.0f; }

	// Premier echantillon k tel que time(k) >= t (dichotomie)
	int lowerBound(float t) const;

	// Export CSV de tout le buffer. excelFr : separateur ';' et virgule decimale.
	bool exportCsv(const std::string& path, bool excelFr, std::string* error) const;

	// true si des canaux n'ont pas encore ete trouves (dataref publie plus tard)
	bool hasUnresolved() const;
	void retryResolve();

private:
	std::vector<Channel> mChannels;
	std::vector<float>   mTimes;
	int    mHead = 0;     // prochaine case a ecrire
	int    mSize = 0;
	double mT0 = -1.0;    // temps sim du premier echantillon
	double mLastSimTime = -1.0;
	double mLastSampleTime = -1.0;
	int    mColorIndex = 0;
	XPLMDataRef mSimTime = nullptr;
};

} // namespace xplotter

#endif // XPLOTTER_RECORDER_H
