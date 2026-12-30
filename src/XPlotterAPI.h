#pragma once
#ifndef XPLOTTER_API_H
#define XPLOTTER_API_H

// ============================================================================
//  API publique de XPlotter (a inclure par les plugins qui veulent lui
//  envoyer des datarefs a tracer).
//
//  Le seul vrai contrat est le dataref : XPlotter trace n'importe quel
//  dataref (X-Plane ou plugin). Ce message n'est qu'un raccourci :
//
//      XPLMPluginID p = XPLMFindPluginBySignature(XPLOTTER_PLUGIN_SIG);
//      if (p != XPLM_NO_PLUGIN_ID)
//          XPLMSendMessageToPlugin(p, XPLOTTER_MSG_ADD_CHANNEL, (void*)"sim/flightmodel/position/indicated_airspeed");
// ============================================================================

// Signature du plugin XPlotter (XPluginStart -> outSig)
#define XPLOTTER_PLUGIN_SIG "nemov31.xplotter"

// Version de XPlotter (affichee dans le Plugin Admin d'X-Plane)
#define XPLOTTER_VERSION "1.1.0"

// Message XPLMSendMessageToPlugin : inParam = const char* nom du dataref,
// eventuellement suffixe par "[i]" (un element de tableau), "[a-b]" (elements
// a a b) ou "[*]" (tous les elements, 64 au plus) : voir Recorder::expandSpec.
// Canal calcule : "=expression" ou "=nom: expression" (syntaxe : Formula.h).
// Les messages < 0x00FFFFFF sont reserves a X-Plane ; une commande definie
// par un plugin n'a pas le bit de poids fort (convention du SDK).
#define XPLOTTER_MSG_ADD_CHANNEL 0x58504C01  /* 'XPL' 01 */

#endif // XPLOTTER_API_H
