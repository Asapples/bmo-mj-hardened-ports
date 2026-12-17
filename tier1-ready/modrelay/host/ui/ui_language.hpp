#pragma once
#include <cstring>
#include <string>
namespace multiplayer::localization {
enum class Language : unsigned { English, French };
inline Language language=Language::English;
struct Translation {const char* french;const char* english;};
inline constexpr Translation translations[]={
    {"Pseudo invalide : 24 caractères / 48 octets UTF-8 maximum ; aucun caractère invisible ou de contrôle.","Invalid nickname: maximum 24 characters / 48 UTF-8 bytes; invisible and control characters are not allowed."},
    {"ROM incompatible","Incompatible ROM"},
    {"Version du jeu","Game version"},
    {"Non vérifiée","Not verified"},
    {"Son des notifications","Notification sound"},
    {"Connexion","Connection"},
    {"Tchat","Chat"},
    {"Diagnostic","Diagnostics"},
    {"Interface","Interface"},
    {"NAVIGATION","NAVIGATION"},
    {"PARTIE EN LIGNE","ONLINE"},
    {"HORS LIGNE","OFFLINE"},
    {"Recherche…","Searching…"},
    {"Scanner le jeu","Scan game"},
    {"État de la connexion","Connection status"},
    {"Joueurs présents","Players in room"},
    {"Aucun joueur dans le groupe.","No players in the room."},
    {"Vous","You"},
    {"En ligne","Online"},
    {"Pseudo Steam","Steam nickname"},
    {"%u compagnon(s)","%u player(s)"},
    {"Aucun message","No messages"},
    {"Envoyez le premier message à votre groupe.","Send the first message to your group."},
    {"Rejoignez une partie pour discuter.","Join a room to chat."},
    {"Envoyé","Sent"},
    {"Écrire à votre groupe…","Message your group…"},
    {"Envoyer","Send"},
    {"Message vide/invalide, envois trop rapides ou file pleine.","Invalid or empty message, sending too fast, or queue full."},
    {"Émulateur","Emulator"},
    {"Partie","Room"},
    {"Détecté","Detected"},
    {"Non détecté","Not detected"},
    {"Prêt à jouer","Ready to play"},
    {"En attente","Waiting"},
    {"Connectée","Connected"},
    {"Non connectée","Disconnected"},
    {"CONNEXION MULTIJOUEUR","MULTIPLAYER CONNECTION"},
    {"Jouez à plusieurs","Play together"},
    {"Jouez à\nplusieurs","Play\ntogether"},
    {"Connexion établie","Connected"},
    {"Configuration de la connexion","Connection setup"},
    {"Mode de connexion","Connection mode"},
    {"Votre serveur","Direct server"},
    {"Connexion directe · IP et port","Direct connection · IP and port"},
    {"Salons Steam","Steam lobbies"},
    {"Parties publiques ou privées","Public or private rooms"},
    {"Serveur direct","Direct server"},
    {"<  Changer de mode","<  Change mode"},
    {"ADRESSE DU SERVEUR","SERVER ADDRESS"},
    {"Se déconnecter","Disconnect"},
    {"ADRESSE IPv4","IPv4 ADDRESS"},
    {"Connexion…","Connecting…"},
    {"Se connecter","Connect"},
    {"Salon privé","Private lobby"},
    {"Créer un salon","Create lobby"},
    {"Actualiser","Refresh"},
    {"Identifiant du salon","Lobby ID"},
    {"Rejoindre","Join"},
    {"Parties disponibles","Available rooms"},
    {"Aucun salon disponible.","No lobbies available."},
    {"Rejoindre ce salon","Join lobby"},
    {"Salon %llu","Lobby %llu"},
    {"%u / %u joueurs","%u / %u players"},
    {"Copier l’identifiant","Copy ID"},
    {"Inviter via Steam","Invite via Steam"},
    {"Quitter le salon","Leave lobby"},
    {"%u / %u joueurs · %u distants actifs","%u / %u players · %u active remote players"},
    {"Jeu non détecté","Game not detected"},
    {"Taille de l’interface","Interface size"},
    {"Échelle de l’interface","Interface scale"},
    {"Réinitialiser","Reset"},
    {"Typographies Cinzel & Manrope · SIL Open Font License","Cinzel & Manrope fonts · SIL Open Font License"},
    {"TRAMES REÇUES","FRAMES RECEIVED"},
    {"Jeu local","Local game"},
    {"Protocole","Protocol"},
    {"Processus","Process"},
    {"État","Status"},
    {"Joueurs distants","Remote players"},
    {"Deconnecte","Disconnected"},
    {"Overlay Steam indisponible","Steam overlay unavailable"},
    {"Langue","Language"},
    {"Accès anticipé — Version ","Early Access — Version "},
};
inline const char* tr(const char* text) {
    for(const auto& entry:translations)
        if(std::strcmp(text,entry.french)==0 || std::strcmp(text,entry.english)==0)
            return language==Language::French?entry.french:entry.english;
    return text; // Names, chat messages and external library details stay intact.
}
inline std::string status(const std::string& text) {
    for(const auto& entry:translations)if(text==entry.french || text==entry.english)return tr(text.c_str());
    constexpr const char* prefix="Creation du salon Steam impossible (";
    if(text.compare(0,std::strlen(prefix),prefix)==0)
        return language==Language::French?text:std::string("Unable to create Steam lobby (")+text.substr(std::strlen(prefix));
    constexpr const char* steam="Steam indisponible : ";
    if(text.compare(0,std::strlen(steam),steam)==0)
        return language==Language::French?text:std::string("Steam unavailable: ")+text.substr(std::strlen(steam));
    return text;
}
}
