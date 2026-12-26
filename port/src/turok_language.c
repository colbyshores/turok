/* turok_language.c -- the game's text in French, Spanish, Italian and German (port/include/turok_language.h).
 *
 * The game draws every string through COnScreen__DrawText, so the text is translated there, by its English words. The German
 * is the original source's own (its GERMAN blocks), spelling as shipped; the rest is the port's.
 *
 * An English string with a digit the game writes into it ("level 0 key", "0 keys to find") is listed with a 0. */
#include "turok_language.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { const char *en, *to[TUROK_LANGUAGES - 1]; } Entry;

/* French, Spanish, Italian, German. Sorted by the English bytes: the lookup is a binary search (tools/test_language.py, which
 * also checks that every text fits its place on the screen). */
static const Entry s_text[] = {
    { "\x0d\x1e\x26\x29\x2d\x32\x0e",                                            /* "empty", in the controller pak's characters */
      { "\x0d\x2f\x22\x1d\x1e\x0e", "\x0d\x2f\x1a\x1c\x22\x28\x0e", "\x0d\x2f\x2e\x28\x2d\x28\x0e", "\x0d\x25\x1e\x1e\x2b\x0e" } },
    { "0 key to find", { "0 clé à trouver", "0 llave por encontrar", "0 chiave da trovare", "0 schlüssel zu finden" } },
    { "0 keys to find", { "0 clés à trouver", "0 llaves por encontrar", "0 chiavi da trovare", "0 schlüssel zu finden" } },
    { "1 grenade", { "1 grenade", "1 granada", "1 granata", "1 granate" } },
    { "10 health", { "10 points de santé", "10 de salud", "10 punti salute", "10 gesundheit" } },
    { "15 tek arrows", { "15 flèches tek", "15 flechas tek", "15 frecce tek", "15 tek pfeile" } },
    { "2 health", { "2 points de santé", "2 de salud", "2 punti salute", "2 gesundheit" } },
    { "25 health", { "25 points de santé", "25 de salud", "25 punti salute", "25 gesundheit" } },
    { "2x antialiasing off", { "anticrénelage 2x non", "antialiasing 2x no", "antialiasing 2x no", "2x glättung aus" } },
    { "2x antialiasing on", { "anticrénelage 2x oui", "antialiasing 2x sí", "antialiasing 2x sì", "2x glättung ein" } },
    { "30 arrows", { "30 flèches", "30 flechas", "30 frecce", "30 pfeile" } },
    { "30 fps cap off", { "limite 30 fps non", "límite 30 fps no", "limite 30 fps no", "30 fps limit aus" } },
    { "30 fps cap on", { "limite 30 fps oui", "límite 30 fps sí", "limite 30 fps sì", "30 fps limit ein" } },
    { "3d depth high", { "relief 3d fort", "relieve 3d alto", "rilievo 3d alto", "3d tiefe stark" } },
    { "3d depth low", { "relief 3d faible", "relieve 3d bajo", "rilievo 3d basso", "3d tiefe gering" } },
    { "3d depth max", { "relief 3d maximum", "relieve 3d máximo", "rilievo 3d massimo", "3d tiefe maximal" } },
    { "3d depth med", { "relief 3d moyen", "relieve 3d medio", "rilievo 3d medio", "3d tiefe mittel" } },
    { "3d style classic", { "style 3d classique", "estilo 3d clásico", "stile 3d classico", "3d stil klassisch" } },
    { "3d style deep", { "style 3d profond", "estilo 3d profundo", "stile 3d profondo", "3d stil tief" } },
    { "4 rockets", { "4 roquettes", "4 cohetes", "4 razzi", "4 rakaten" } },
    { "5 tek arrows", { "5 flèches tek", "5 flechas tek", "5 frecce tek", "5 tek pfeile" } },
    { "800 pixels off", { "800 pixels non", "800 píxeles no", "800 pixel no", "800 pixel aus" } },
    { "800 pixels on", { "800 pixels oui", "800 píxeles sí", "800 pixel sì", "800 pixel ein" } },
    { "a turok game", { "une partie turok", "una partida de turok", "una partita di turok", "muss ersetzt werden" } },
    { "access to level 2", { "accès au niveau 2", "acceso al nivel 2", "accesso al livello 2", "zugang zu level 2" } },
    { "access to level 3", { "accès au niveau 3", "acceso al nivel 3", "accesso al livello 3", "zugang zu level 3" } },
    { "access to level 4", { "accès au niveau 4", "acceso al nivel 4", "accesso al livello 4", "zugang zu level 4" } },
    { "access to level 5", { "accès au niveau 5", "acceso al nivel 5", "accesso al livello 5", "zugang zu level 5" } },
    { "access to level 6", { "accès au niveau 6", "acceso al nivel 6", "accesso al livello 6", "zugang zu level 6" } },
    { "access to level 7", { "accès au niveau 7", "acceso al nivel 7", "accesso al livello 7", "zugang zu level 7" } },
    { "access to level 8", { "accès au niveau 8", "acceso al nivel 8", "accesso al livello 8", "zugang zu level 8" } },
    { "activated", { "triche activée", "truco activado", "trucco attivato", "aktiviert" } },
    { "aim speed", { "vit. visée", "vel. mira", "vel. mira", "zieltempo" } },
    { "alien infantry", { "infanterie alien", "infantería alienígena", "fanteria aliena", "ausserirdische infanterie" } },
    { "alien weapon", { "arme alien", "arma alienígena", "arma aliena", "alienwaffe" } },
    { "all keys", { "toutes les clés", "todas las llaves", "tutte le chiavi", "alle shlüssel" } },
    { "all keys on", { "toutes les clés", "todas las llaves", "tutte le chiavi", "alle schlüssel in" } },
    { "all map", { "carte complète", "mapa completo", "mappa completa", "ganze karte" } },
    { "all map off", { "carte complète non", "mapa completo no", "mappa completa no", "ganze karte aus" } },
    { "all map on", { "carte complète oui", "mapa completo sí", "mappa completa sì", "ganze karte ein" } },
    { "all weapons", { "toutes les armes", "todas las armas", "tutte le armi", "alle wafen" } },
    { "all weapons off", { "toutes les armes non", "todas las armas no", "tutte le armi no", "alle waffen aus" } },
    { "all weapons on", { "toutes les armes oui", "todas las armas sí", "tutte le armi sì", "alle waffen ein" } },
    { "ammo type", { "munitions", "munición", "munizioni", "munition" } },
    { "ancient warrior", { "guerrier ancien", "guerrero ancestral", "guerriero antico", "krieger" } },
    { "are you sure", { "êtes vous sûr", "estás seguro", "sei sicuro", "bist du sicher" } },
    { "arrows", { "flèches", "flechas", "frecce", "pfeile" } },
    { "assault rifle", { "fusil d'assaut", "fusil de asalto", "fucile d'assalto", "flinte" } },
    { "attack robot", { "robot d'attaque", "robot de ataque", "robot d'attacco", "kampfroboter" } },
    { "auto shotgun", { "fusil à pompe auto", "escopeta automática", "fucile a pompa auto", "maschinenpistole" } },
    { "back", { "retour", "atrás", "indietro", "zurück" } },
    { "back ", { "reculer", "atrás", "indietro", "zurück" } },
    { "backpack", { "sac à dos", "mochila", "zaino", "rucksack" } },
    { "best time", { "meilleur temps", "mejor tiempo", "miglior tempo", "bestzeit" } },
    { "big enemy mode", { "ennemis géants", "enemigos gigantes", "nemici giganti", "modus grosse gegner" } },
    { "big head sesh off", { "grosses têtes non", "cabezas grandes no", "teste giganti no", "modus grosse köpfe aus" } },
    { "big head sesh on", { "grosses têtes oui", "cabezas grandes sí", "teste giganti sì", "modus grosse köpfe ein" } },
    { "big heads", { "grosses têtes", "cabezas grandes", "teste giganti", "grosse köpfe" } },
    { "box of bullets", { "boîte de balles", "caja de balas", "scatola di proiettili", "schachtel kugeln" } },
    { "box of explosive shells",
      { "boîte de cartouches explosives", "caja de cartuchos explosivos", "scatola di cartucce esplosive",
        "schachtel explosionspatronen" } },
    { "box of grenades", { "boîte de grenades", "caja de granadas", "scatola di granate", "schachtel granaten" } },
    { "box of shotgun shells",
      { "boîte de cartouches", "caja de cartuchos", "scatola di cartucce", "schachtel gewehrpatronen" } },
    { "button to exit", { "appuyez pour quitter", "pulsa para salir", "premi per uscire", "verlassen taste drücken" } },
    { "campaigner warp", { "warp campaigner", "warp campaigner", "warp campaigner", "warp zum campaigner" } },
    { "campaigners sergeant",
      { "sergent du campaigner", "sargento del campaigner", "sergente del campaigner", "campaigner hauptmann" } },
    { "campaigners soldier",
      { "soldat du campaigner", "soldado del campaigner", "soldato del campaigner", "campaigner soldat" } },
    { "can not delete", { "effacement impossible", "no se puede borrar", "impossibile eliminare", "löschen nicht möglich" } },
    { "cancel", { "annuler", "cancelar", "annulla", "abbruch" } },
    { "cancel download", { "annuler le transfert", "cancelar descarga", "annulla download", "download abbrechen" } },
    { "cancelled", { "annulé", "cancelado", "annullato", "abgebrochen" } },
    { "cheat code", { "code de triche", "código de truco", "codice trucco", "cheat code" } },
    { "cheat menu", { "menu triche", "menú de trucos", "menu trucchi", "cheat menü" } },
    { "check for updates",
      { "chercher mises à jour", "buscar actualización", "cerca aggiornamenti", "nach updates suchen" } },
    { "check on the title screen",
      { "voir à l'écran titre", "busca desde el título", "cerca dal menu titolo", "im titelbild suchen" } },
    { "checking", { "recherche", "buscando", "ricerca", "suche läuft" } },
    { "checking for updates...",
      { "recherche de mises à jour...", "buscando actualizaciones...", "ricerca aggiornamenti...", "suche nach updates..." } },
    { "checkpoint", { "checkpoint", "punto de control", "checkpoint", "checkpoint" } },
    { "chronosceptor", { "chronosceptre", "cronocetro", "cronoscettro", "chronosceptor" } },
    { "chronosceptor piece",
      { "fragment du chronosceptre", "pieza del cronocetro", "pezzo del cronoscettro", "chronosceptor teil" } },
    { "clear", { "effacer", "borrar", "cancella", "leeren" } },
    { "clip", { "chargeur", "cargador", "caricatore", "magazin" } },
    { "code", { "invalide", "no válido", "non valido", "code" } },
    { "connecting - B cancels",
      { "connexion - B pour annuler", "conectando - B cancela", "connessione - B annulla", "verbinde - B bricht ab" } },
    { "control stick", { "stick analogique", "stick analógico", "stick analogico", "analog stick" } },
    { "controllers attached", { "n'est branchée", "conectados", "collegato", "gefunden, bitte" } },
    { "controls", { "commandes", "controles", "comandi", "steuerung" } },
    { "could not check", { "recherche impossible", "error al buscar", "ricerca fallita", "suche fehlgeschlagen" } },
    { "could not check for updates",
      { "recherche de mises à jour impossible", "no se pudo buscar actualizaciones", "ricerca aggiornamenti fallita",
        "suche nach updates fehlgeschlagen" } },
    { "crosshair dot", { "viseur point", "mira punto", "mirino punto", "fadenkreuz punkt" } },
    { "crosshair off", { "viseur non", "mira no", "mirino no", "fadenkreuz aus" } },
    { "crosshair on", { "viseur oui", "mira sí", "mirino sì", "fadenkreuz ein" } },
    { "defaults", { "par défaut", "por defecto", "predefiniti", "standard" } },
    { "delete", { "supprimer", "borrar", "elimina", "löschen" } },
    { "demon", { "démon", "demonio", "demone", "dämon" } },
    { "demon lord", { "seigneur démon", "señor demonio", "signore dei demoni", "dämon anführer" } },
    { "desktop", { "bureau", "escritorio", "desktop", "desktop" } },
    { "dimetrodon", { "dimétrodon", "dimetrodonte", "dimetrodonte", "dimetrodon" } },
    { "disco mode", { "mode disco", "modo disco", "modalità disco", "disco modus" } },
    { "disco mode off", { "mode disco non", "modo disco no", "modalità disco no", "disco modus aus" } },
    { "disco mode on", { "mode disco oui", "modo disco sí", "modalità disco sì", "disco modus ein" } },
    { "display", { "affichage", "pantalla", "schermo", "anzeige" } },
    { "do you wish to", { "voulez vous", "quieres", "vuoi", "möchtest du das" } },
    { "down zooms out", { "bas zoom arrière", "abajo aleja", "giù allontana", "unten verkleinert" } },
    { "downloading", { "téléchargement", "descargando", "scaricamento", "lädt herunter" } },
    { "downloading update %d%% - B cancels",
      { "téléchargement %d%% - B pour annuler", "descargando %d%% - B cancela", "scaricamento %d%% - B annulla",
        "update wird geladen %d%% - B bricht ab" } },
    { "dpad down", { "pad bas", "cruz abajo", "croce giù", "dpad unten" } },
    { "dpad left", { "pad gauche", "cruz izq.", "croce sx", "dpad links" } },
    { "dpad right", { "pad droite", "cruz der.", "croce dx", "dpad rechts" } },
    { "dpad up", { "pad haut", "cruz arriba", "croce su", "dpad oben" } },
    { "draw distance", { "distance d'affichage", "distancia de visión", "distanza visiva", "sichtweite" } },
    { "easy skill", { "facile", "fácil", "facile", "leicht" } },
    { "effects", { "effets", "efectos", "effetti", "effekte" } },
    { "energy cell", { "cellule d'énergie", "célula de energía", "cella d'energia", "energiezelle" } },
    { "enter", { "valider", "aceptar", "conferma", "eingeben" } },
    { "enter cheat", { "entrer un code", "usar truco", "usa un trucco", "cheat eingeben" } },
    { "enter cheat code", { "entrez le code", "introduce el truco", "inserisci il trucco", "cheat code eingeben" } },
    { "error", { "erreur", "error", "errore", "fehler" } },
    { "error,controller", { "erreur, controller", "error, controller", "errore, controller", "fehler, controller" } },
    { "esc cancel  del clear",
      { "esc annule  suppr vide", "esc salir  supr borrar", "esc esci  canc vuota", "esc abbruch  entf leer" } },
    { "existing game", { "la partie existante", "partida existente", "partita esistente", "übershreiben" } },
    { "exit", { "quitter", "salir", "esci", "beenden" } },
    { "explosive shells", { "cartouches explosives", "cartuchos explosivos", "cartucce esplosive", "explosionspatronen" } },
    { "extra life", { "vie supplémentaire", "vida extra", "vita extra", "1 leben" } },
    { "fire", { "tirer", "disparar", "spara", "feuer" } },
    { "flame light off", { "lumière flammes non", "luz de llamas no", "luce fiamme no", "flammenlicht aus" } },
    { "flame light on", { "lumière flammes oui", "luz de llamas sí", "luce fiamme sì", "flammenlicht ein" } },
    { "fly mode", { "mode vol", "modo vuelo", "modalità volo", "flugmodus" } },
    { "fly mode off", { "mode vol non", "modo vuelo no", "modalità volo no", "flugmodus aus" } },
    { "fly mode on", { "mode vol oui", "modo vuelo sí", "modalità volo sì", "flugmodus ein" } },
    { "forward", { "avancer", "adelante", "avanti", "vor" } },
    { "frame stats log", { "stats fps log", "datos fps log", "dati fps log", "bildrate log" } },
    { "frame stats off", { "stats fps non", "datos fps no", "dati fps no", "bildrate aus" } },
    { "frame stats on", { "stats fps oui", "datos fps sí", "dati fps sì", "bildrate ein" } },
    { "full health", { "santé complète", "salud completa", "salute completa", "volle gesundheit" } },
    { "fullscreen", { "plein écran", "pantalla completa", "schermo intero", "vollbild" } },
    { "fusion cannon", { "canon à fusion", "cañón de fusión", "cannone a fusione", "fusionskanone" } },
    { "fusion charge", { "charge de fusion", "carga de fusión", "carica di fusione", "fusionssprengsatz" } },
    { "gallery", { "galerie", "galería", "galleria", "galerie" } },
    { "game not loaded", { "partie non chargée", "partida no cargada", "partita non caricata", "spiel nicht geladen" } },
    { "game not saved", { "partie non sauvée", "partida no guardada", "partita non salvata", "spiel nicht gespeichert" } },
    { "game saved press", { "partie sauvegardée", "partida guardada", "partita salvata", "spiel gespeichert zum" } },
    { "gamepad", { "manette", "mando", "controller", "gamepad" } },
    { "giant beetle", { "scarabée géant", "escarabajo gigante", "scarabeo gigante", "riesenkäfer" } },
    { "giant dragonfly", { "libellule géante", "libélula gigante", "libellula gigante", "riesenlibelle" } },
    { "glow halos", { "halos oui", "halos sí", "aloni sì", "leuchten ein" } },
    { "glow halos wide", { "halos larges", "halos amplios", "aloni ampi", "leuchten breit" } },
    { "glow off", { "halos non", "halos no", "aloni no", "leuchten aus" } },
    { "green blood", { "sang vert", "sangre verde", "sangue verde", "grünes blut" } },
    { "grenade launcher", { "lance grenades", "lanzagranadas", "lanciagranate", "granatenwerfer" } },
    { "ground detail off", { "détails du sol non", "detalle del suelo no", "dettagli suolo no", "bodendetail aus" } },
    { "ground detail on", { "détails du sol oui", "detalle del suelo sí", "dettagli suolo sì", "bodendetail ein" } },
    { "gyro aim", { "visée gyro", "mira gyro", "mira gyro", "gyro ziel" } },
    { "gyro speed", { "vit. gyro", "vel. gyro", "vel. gyro", "gyro tempo" } },
    { "hard skill", { "difficile", "difícil", "difficile", "schwer" } },
    { "hd textures", { "textures hd", "texturas hd", "texture hd", "hd texturen" } },
    { "heat warp high", { "air chaud fort", "ondas calor fuerte", "onde calore forti", "hitze stark" } },
    { "heat warp low", { "air chaud faible", "ondas calor suave", "onde calore lievi", "hitze gering" } },
    { "heat warp medium", { "air chaud moyen", "ondas calor medio", "onde calore medie", "hitze mittel" } },
    { "heat warp off", { "air chaud non", "ondas calor no", "onde calore no", "hitze aus" } },
    { "hidden in each level",
      { "cachées dans chaque niveau", "ocultas en cada nivel", "nascoste in ogni livello",
        "die in jedem level versteckt sind" } },
    { "high priest", { "grand prêtre", "sumo sacerdote", "sommo sacerdote", "hoher priester" } },
    { "hold view", { "vue maintenue", "mantener vista", "mantieni visuale", "blick halten" } },
    { "horizontal analog", { "analogique horizontal", "analógico horizontal", "analogico orizzontale", "stick horizontal" } },
    { "how do you", { "comment", "cómo", "come", "wie möchtest" } },
    { "hud on bottom screen", { "infos écran du bas", "info pantalla abajo", "info schermo sotto", "anzeigen unten" } },
    { "hud on top screen", { "infos écran du haut", "info pantalla arriba", "info schermo sopra", "anzeigen oben" } },
    { "incompatible", { "incompatible", "incompatible", "incompatibile", "nicht kompatibel" } },
    { "infinite lives", { "vies infinies", "vidas infinitas", "vite infinite", "unendliche leben" } },
    { "infinite lives off", { "vies infinies non", "vidas infinitas no", "vite infinite no", "unendliche leben aus" } },
    { "infinite lives on", { "vies infinies oui", "vidas infinitas sí", "vite infinite sì", "unendliche leben ein" } },
    { "install update",
      { "installer mise à jour", "instalar actualización", "installa aggiornamento", "update installieren" } },
    { "installed", { "installé", "instalado", "installato", "installiert" } },
    { "installing", { "installation", "instalando", "installazione", "wird installiert" } },
    { "installing %d%% - do not turn off the power",
      { "installation %d%% - n'éteignez pas la console", "instalando %d%% - no apagues la consola",
        "installazione %d%% - non spegnere la console", "installiere %d%% - nicht ausschalten" } },
    { "instructions", { "instructions", "instrucciones", "istruzioni", "anleitung" } },
    { "invalid", { "code", "código", "codice", "ungültiger" } },
    { "invert look", { "vue inversée", "vista invertida", "visuale invertita", "blick invertiert" } },
    { "invincibility", { "invincibilité", "invencibilidad", "invincibilità", "unverwundbarkeit" } },
    { "invincibility off", { "invincibilité non", "invencibilidad no", "invincibilità no", "unverwundbarkeit aus" } },
    { "invincibility on", { "invincibilité oui", "invencibilidad sí", "invincibilità sì", "unverwundbarkeit ein" } },
    { "jump", { "sauter", "saltar", "salta", "sprung" } },
    { "keys", { "clés", "llaves", "chiavi", "schlüssel" } },
    { "killer fish", { "poisson tueur", "pez asesino", "pesce assassino", "killerfisch" } },
    { "killer plant", { "plante tueuse", "planta asesina", "pianta assassina", "killerpflanze" } },
    { "language english", { "langue français", "idioma español", "lingua italiano", "sprache deutsch" } },
    { "large energy cell",
      { "grande cellule d'énergie", "célula de energía grande", "grande cella d'energia", "gross energiezelle" } },
    { "leaper", { "sauteur", "saltador", "saltatore", "springer" } },
    { "left handed", { "gaucher", "zurdo", "mancino", "linkshänder" } },
    { "left prev enemy",
      { "gauche ennemi précédent", "izquierda enemigo anterior", "sinistra nemico precedente", "links zeigt vorigen gegner" } },
    { "level 0 key", { "clé du niveau 0", "llave del nivel 0", "chiave del livello 0", "schlüssel für level 0" } },
    { "level icons", { "clés des niveaux", "llaves de nivel", "chiavi livelli", "level schlüssel" } },
    { "level warp 0", { "warp niveau 0", "warp nivel 0", "warp livello 0", "level warp 0" } },
    { "load", { "charger", "cargar", "carica", "laden" } },
    { "load game", { "charger partie", "cargar partida", "carica partita", "spiel laden" } },
    { "locate the hub ruins",
      { "trouvez les ruines centrales", "busca las ruinas centrales", "trova le rovine centrali", "finde das ruinenzentrum" } },
    { "locate the keys", { "trouvez les clés", "busca las llaves", "trova le chiavi", "finde die schlüssel" } },
    { "longhunter warp", { "warp longhunter", "warp longhunter", "warp longhunter", "warp zum longhunter" } },
    { "look sensitivity", { "sensibilité de la vue", "sensibilidad de vista", "sensibilità visuale", "blick sensibilität" } },
    { "low armor", { "armure faible", "armadura baja", "armatura bassa", "rüstung shwach" } },
    { "low health", { "santé faible", "salud baja", "salute bassa", "gesundheit schwach" } },
    { "mantis warp", { "warp mante", "warp mantis", "warp mantide", "warp zur anbeterin" } },
    { "map", { "carte", "mapa", "mappa", "karte" } },
    { "minigun", { "minigun", "minigun", "minigun", "minigewehr" } },
    { "minigun ammo", { "munitions de minigun", "munición de minigun", "munizioni per minigun", "miniflinten munition" } },
    { "mortal wound", { "blessure mortelle", "herida mortal", "ferita mortale", "tödliche wunde" } },
    { "move c stick", { "marche stick c", "mover stick c", "muovi stick c", "laufen c stick" } },
    { "move circle pad", { "marche pad circulaire", "mover botón deslizante", "muovi pad scorrevole", "laufen schiebepad" } },
    { "move sensitivity",
      { "sensibilité mouvement", "sensibilidad al mover", "sensibilità movimento", "lauf sensibilität" } },
    { "music volume", { "volume musique", "volumen de música", "volume musica", "musik lautstärke" } },
    { "must save over", { "il faut écraser", "hay que reemplazar", "devi sovrascrivere", "ein turok spielstand" } },
    { "n64 textures", { "textures n64", "texturas n64", "texture n64", "n64 texturen" } },
    { "n64 textures raw", { "textures n64 brutes", "texturas n64 brutas", "texture n64 grezze", "n64 texturen roh" } },
    { "new models", { "nouveaux modèles", "modelos nuevos", "nuovi modelli", "neue modelle" } },
    { "new note", { "nouveau fichier", "nuevo archivo", "nuovo file", "neuen slot schaffen" } },
    { "new version", { "nouvelle version", "nueva versión", "nuova versione", "neue version" } },
    { "no", { "non", "no", "no", "nein" } },
    { "no blood", { "sans sang", "sin sangre", "senza sangue", "kein blut" } },
    { "no controller", { "aucun controller", "ningún controller", "nessun controller", "kein controller" } },
    { "no room", { "plus de place", "no hay espacio", "spazio esaurito", "kein platz" } },
    { "no valid files", { "aucun fichier valide", "sin archivos válidos", "nessun file valido", "keine gültigen dateien" } },
    { "none", { "aucun", "ninguno", "nessuno", "keine" } },
    { "normal look", { "vue normale", "vista normal", "visuale normale", "blick normal" } },
    { "normal skill", { "normal", "normal", "normale", "normal" } },
    { "off", { "non", "no", "no", "aus" } },
    { "on", { "oui", "sí", "sì", "ein" } },
    { "on this level", { "dans ce niveau", "en este nivel", "in questo livello", "in diesem level" } },
    { "opacity", { "opacité", "opacidad", "opacità", "undurchsichtigkeit" } },
    { "options", { "options", "opciones", "opzioni", "optionen" } },
    { "original models", { "modèles d'origine", "modelos originales", "modelli originali", "originalmodelle" } },
    { "pak damaged.", { "pak endommagé.", "pak dañado.", "pak danneggiato.", "pak defekt." } },
    { "pak found", { "pak trouvé", "pak encontrado", "pak trovato", "pak gefunden" } },
    { "pause", { "pause", "pausa", "pausa", "pause" } },
    { "pen and ink", { "plume et encre", "pluma y tinta", "penna e inchiostro", "feder und tinte" } },
    { "pen and ink mode off",
      { "plume et encre non", "pluma y tinta no", "penna e inchiostro no", "modus feder und tinte aus" } },
    { "pen and ink mode on",
      { "plume et encre oui", "pluma y tinta sí", "penna e inchiostro sì", "modus feder und tinte ein" } },
    { "pistol", { "pistolet", "pistola", "pistola", "pistole" } },
    { "please wait", { "patientez", "espera", "attendere", "bitte warten" } },
    { "poacher", { "braconnier", "cazador furtivo", "bracconiere", "wilddied" } },
    { "preset custom", { "effets perso", "efectos propios", "effetti su misura", "stufe eigene" } },
    { "preset high", { "effets hauts", "efectos altos", "effetti alti", "stufe hoch" } },
    { "preset low", { "effets bas", "efectos bajos", "effetti bassi", "stufe gering" } },
    { "preset medium", { "effets moyens", "efectos medios", "effetti medi", "stufe mittel" } },
    { "preset off", { "effets non", "efectos no", "effetti no", "stufe aus" } },
    { "press a key", { "appuyez", "pulsa tecla", "premi tasto", "taste drücken" } },
    { "press button", { "appuyez", "pulsa botón", "premi tasto", "taste wählen" } },
    { "pteranodon", { "ptéranodon", "pteranodon", "pteranodonte", "pterandon" } },
    { "pulse rifle", { "fusil à impulsion", "rifle de pulsos", "fucile a impulsi", "impulsgewehr" } },
    { "purdy colors", { "jolies couleurs", "colores bonitos", "colori carini", "hübsche farben" } },
    { "purdy colors off", { "jolies couleurs non", "colores bonitos no", "colori carini no", "hübsche farben aus" } },
    { "purdy colors on", { "jolies couleurs oui", "colores bonitos sí", "colori carini sì", "hübsche farben ein" } },
    { "purlin", { "purlin", "purlin", "purlin", "riese" } },
    { "quack mode", { "mode quack", "modo quack", "modalità quack", "quark modus" } },
    { "quack mode off", { "mode quack non", "modo quack no", "modalità quack no", "quark modus aus" } },
    { "quack mode on", { "mode quack oui", "modo quack sí", "modalità quack sì", "quark modus ein" } },
    { "quad rocket launcher",
      { "lance roquettes quadruple", "lanzacohetes cuádruple", "lanciarazzi quadruplo", "quad raketenwerfer" } },
    { "quickload", { "charger", "cargar", "carica", "laden" } },
    { "quicksave", { "sauver", "guardar", "salva", "sichern" } },
    { "quit game", { "quitter le jeu", "salir del juego", "esci dal gioco", "spiel beenden" } },
    { "quit training", { "quitter entraînement", "dejar entrenamiento", "lascia addestramento", "training beenden" } },
    { "raptor mech", { "raptor mécanique", "raptor mecánico", "raptor meccanico", "mech raptor" } },
    { "recenter view", { "recentrer la vue", "centrar la vista", "ricentra visuale", "blick zentrieren" } },
    { "red blood", { "sang rouge", "sangre roja", "sangue rosso", "rotes blut" } },
    { "resolution", { "résolution", "resolución", "risoluzione", "auflösung" } },
    { "restart game", { "recommencer", "reiniciar juego", "ricomincia", "spiel neu starten" } },
    { "restart now", { "redémarrer", "reiniciar ahora", "riavvia ora", "jetzt neu starten" } },
    { "resume game", { "reprendre", "continuar", "riprendi", "spiel fortsetzen" } },
    { "right handed", { "droitier", "diestro", "destrorso", "rechtshänder" } },
    { "right next enemy",
      { "droite ennemi suivant", "derecha enemigo siguiente", "destra nemico successivo", "rechts zeigt nächsten gegner" } },
    { "rotates view", { "tourne la vue", "gira la vista", "ruota la visuale", "dreht sichtfeld" } },
    { "save", { "sauver", "guardar", "salva", "speichern" } },
    { "save over", { "écraser", "reemplazar", "sovrascrivere", "vorhandenes spiel" } },
    { "save your game", { "sauver la partie", "guardar la partida", "salvare la partita", "spiel sichern" } },
    { "sfx volume", { "volume effets", "volumen de efectos", "volume effetti", "soundeffekt lautstärke" } },
    { "shockwave weapon", { "arme à onde de choc", "arma de onda de choque", "arma a onda d'urto", "druckwellenwaffe" } },
    { "shotgun", { "fusil à pompe", "escopeta", "fucile a pompa", "gewehr" } },
    { "shotgun shells", { "cartouches", "cartuchos", "cartucce", "gewehrpatronen" } },
    { "show all", { "tout voir", "ver todo", "vedi tutto", "alles zeigen" } },
    { "show all enemies", { "voir les ennemis", "ver enemigos", "vedi i nemici", "alle gegner zeigen" } },
    { "show credits", { "voir les crédits", "ver créditos", "vedi i crediti", "mitarbeiter" } },
    { "sludge beast", { "bête des marais", "bestia del fango", "bestia del fango", "schlammungeheuer" } },
    { "spirit mode", { "mode esprit", "modo espíritu", "modalità spirito", "geistmodus" } },
    { "spirit mode off", { "mode esprit non", "modo espíritu no", "modalità spirito no", "geistmodus aus" } },
    { "spirit mode on", { "mode esprit oui", "modo espíritu sí", "modalità spirito sì", "geistmodus ein" } },
    { "spiritual invincibility",
      { "invincibilité spirituelle", "invencibilidad espiritual", "invincibilità spirituale", "spirituelle unverwundbarkeit" } },
    { "start game", { "commencer", "empezar juego", "inizia partita", "spiel starten" } },
    { "strafe l", { "gauche", "izquierda", "sinistra", "links" } },
    { "strafe r", { "droite", "derecha", "destra", "rechts" } },
    { "subterranean", { "souterrain", "subterráneo", "sotterraneo", "unterirdischer" } },
    { "sun rays off", { "rayons du soleil non", "rayos de sol no", "raggi di sole no", "strahlen aus" } },
    { "sun rays on", { "rayons du soleil oui", "rayos de sol sí", "raggi di sole sì", "strahlen ein" } },
    { "sun shadows off", { "ombres du soleil non", "sombras del sol no", "ombre del sole no", "schatten aus" } },
    { "sun shadows on", { "ombres du soleil oui", "sombras del sol sí", "ombre del sole sì", "schatten ein" } },
    { "sun shadows shaped", { "ombres détaillées", "sombras detalladas", "ombre dettagliate", "schatten geformt" } },
    { "sunlight high at load", { "soleil fort", "sol fuerte", "sole forte", "sonne stark" } },
    { "sunlight low at load", { "soleil faible", "sol suave", "sole lieve", "sonne gering" } },
    { "sunlight mid at load", { "soleil moyen", "sol medio", "sole medio", "sonne mittel" } },
    { "sunlight stock", { "soleil d'origine", "sol original", "sole originale", "sonne original" } },
    { "tek armor", { "armure tek", "armadura tek", "armatura tek", "tek rüstung" } },
    { "tek arrows", { "flèches tek", "flechas tek", "frecce tek", "tek pfeile" } },
    { "tek bow", { "arc tek", "arco tek", "arco tek", "tek bogen" } },
    { "the ancient city", { "la cité ancienne", "la ciudad antigua", "la città antica", "die alte stadt" } },
    { "the catacombs", { "les catacombes", "las catacumbas", "le catacombe", "die katakomben" } },
    { "the final confrontation",
      { "la confrontation finale", "el enfrentamiento final", "lo scontro finale", "die letzte konfrontation" } },
    { "the jungle", { "la jungle", "la jungla", "la giungla", "der dschungel" } },
    { "the lost land", { "la terre perdue", "la tierra perdida", "la terra perduta", "das verlorene land" } },
    { "the ruins", { "les ruines", "las ruinas", "le rovine", "die ruinen" } },
    { "the treetop village",
      { "le village dans les arbres", "la aldea en los árboles", "il villaggio sugli alberi", "das dorf in den baumwipfeln" } },
    { "the update starts on the title screen",
      { "la mise à jour démarre à l'écran titre", "la actualización empieza en el título",
        "l'aggiornamento parte dal menu titolo", "das update startet im titelbild" } },
    { "there are no", { "aucune manette", "no hay mandos", "nessun controller", "controller nicht" } },
    { "this game", { "cette partie", "esta partida", "questa partita", "diesen spielstand" } },
    { "this level found", { "du niveau trouvées", "del nivel encontradas", "del livello trovate", "diesem level gefunden" } },
    { "this version", { "cette version", "esta versión", "questa versione", "diese version" } },
    { "time", { "temps", "tiempo", "tempo", "zeit" } },
    { "time challenge", { "contre la montre", "contrarreloj", "sfida a tempo", "wettlauf mit der zeit" } },
    { "tiny enemy mode", { "ennemis minuscules", "enemigos diminutos", "nemici minuscoli", "modus kleine gegner" } },
    { "tiny enemy mode off",
      { "ennemis minuscules non", "enemigos diminutos no", "nemici minuscoli no", "modus kleine gegner aus" } },
    { "tiny enemy mode on",
      { "ennemis minuscules oui", "enemigos diminutos sí", "nemici minuscoli sì", "modus kleine gegner ein" } },
    { "to open level portals",
      { "pour ouvrir les portails", "para abrir los portales", "per aprire i portali", "um die leveltore zu öffnen" } },
    { "to the nintendo 64", { "sur la nintendo 64", "a la nintendo 64", "al nintendo 64", "neustarten" } },
    { "too many files", { "trop de fichiers", "demasiados archivos", "troppi file", "zu viele dateien" } },
    { "touch aim", { "tactile", "táctil", "mira touch", "touch ziel" } },
    { "training", { "entraînement", "entrenamiento", "addestramento", "training" } },
    { "trex warp", { "warp trex", "warp trex", "warp trex", "warp zum trex" } },
    { "triceratops", { "tricératops", "triceratops", "triceratopo", "trizeratops" } },
    { "tutorial", { "tutoriel", "tutorial", "tutorial", "einführung" } },
    { "ultra health", { "ultra santé", "ultra salud", "ultra salute", "super gesundheit" } },
    { "unlimited ammo", { "munitions infinies", "munición infinita", "munizioni infinite", "unendliche munition" } },
    { "unlimited ammo off",
      { "munitions infinies non", "munición infinita no", "munizioni infinite no", "unbegrenzte munition aus" } },
    { "unlimited ammo on",
      { "munitions infinies oui", "munición infinita sí", "munizioni infinite sì", "unbegrenzte munition ein" } },
    { "up to date", { "à jour", "actualizado", "aggiornato", "aktuell" } },
    { "up zooms in", { "haut zoom avant", "arriba acerca", "su avvicina", "oben vergrössert" } },
    { "update %s available - press Y to update",
      { "mise à jour %s disponible - appuyez sur Y", "actualización %s disponible - pulsa Y",
        "aggiornamento %s disponibile - premi Y", "update %s verfügbar - Y drücken" } },
    { "update check off", { "recherche auto non", "búsqueda auto no", "ricerca auto no", "updatesuche aus" } },
    { "update check on", { "recherche auto oui", "búsqueda auto sí", "ricerca auto sì", "updatesuche ein" } },
    { "update failed - press Y to try again",
      { "échec de la mise à jour - Y pour réessayer", "error al actualizar - pulsa Y para reintentar",
        "aggiornamento fallito - premi Y per riprovare", "update fehlgeschlagen - Y für neuen versuch" } },
    { "update installed - press A to restart",
      { "mise à jour installée - A pour redémarrer", "actualización instalada - pulsa A para reiniciar",
        "aggiornamento installato - premi A per riavviare", "update installiert - A startet neu" } },
    { "updates", { "mises à jour", "actualizaciones", "aggiornamenti", "updates" } },
    { "updates are off", { "mises à jour coupées", "sin actualizaciones", "aggiornamenti spenti", "updates sind aus" } },
    { "use the keys", { "utilisez les clés", "usa las llaves", "usa le chiavi", "und benutze die schlüssel," } },
    { "vertical analog", { "analogique vertical", "analógico vertical", "analogico verticale", "stick vertikal" } },
    { "walk", { "marcher", "andar", "cammina", "gehen" } },
    { "warp level 0", { "warp niveau 0", "warp nivel 0", "warp livello 0", "warp level 0" } },
    { "warp mantis", { "warp mante", "warp mantis", "warp mantide", "warp anbeterin" } },
    { "water baked mirror", { "eau miroir fixe", "agua espejo fijo", "acqua specchio fisso", "wasserspiegel fest" } },
    { "water live mirror", { "eau miroir en direct", "agua espejo en vivo", "acqua specchio live", "wasserspiegel live" } },
    { "water reflection off", { "eau sans reflets", "agua sin reflejos", "acqua senza riflessi", "wasserspiegel aus" } },
    { "water reflects sky",
      { "eau reflète le ciel", "agua refleja el cielo", "acqua riflette il cielo", "wasser zeigt himmel" } },
    { "water ripple glints", { "vagues et éclats", "olas con destellos", "onde con riflessi", "wellen mit glanz" } },
    { "water ripple off", { "vagues non", "olas no", "onde no", "wellen aus" } },
    { "water ripple on", { "vagues oui", "olas sí", "onde sì", "wellen ein" } },
    { "weap next", { "arme suiv.", "arma sig.", "arma succ.", "waffe vor" } },
    { "weap prev", { "arme préc.", "arma ant.", "arma prec.", "waffe zur" } },
    { "windowed", { "fenêtre", "ventana", "finestra", "fenster" } },
    { "wish to play", { "voulez vous jouer", "quieres jugar", "vuoi giocare", "du spielen" } },
    { "yes", { "oui", "sí", "sì", "ja" } },
};
#define ENTRIES ((int) (sizeof s_text / sizeof *s_text))

/* The training messages have other line breaks, and sometimes more lines, than the English: whole messages. */
#define TRAINING_LINES 12
static const struct { int id; const char *line[TUROK_LANGUAGES - 1][TRAINING_LINES]; } s_training[] = {
    { 10001, {
      { "niveau d'entraînement", "", "pour commencer, appuyez", "sur un bouton.", "", "pour quitter à tout moment,",
        "appuyez sur start." },
      { "nivel de entrenamiento", "", "para empezar, pulsa", "cualquier botón.", "", "para salir en todo momento,",
        "pulsa start." },
      { "livello di addestramento", "", "per iniziare, premi", "un pulsante qualsiasi.", "", "per uscire in ogni momento,",
        "premi start." },
      { "trainingslevel", "", "zum anfangen bitte", "beliebigen knopf drücken.", "", "um jederzeit zu beenden,",
        "start drücken." } } },
    { 10002, {
      { "sauter", "", "appuyez sur le bouton r", "pour sauter.", "", "plus vous le maintenez,", "plus turok saute loin." },
      { "saltar", "", "pulsa el botón r", "para saltar.", "", "cuanto más lo mantengas,", "más lejos saltará turok." },
      { "saltare", "", "premi il pulsante r", "per saltare.", "", "più lo tieni premuto,", "più lontano salta turok." },
      { "springen", "", "zum springen", "knopf r drücken.", "", "je länger du den sprungknopf", "gedrückt hältst, desto",
        "weiter bewegt sich turok." } } },
    { 10003, {
      { "nager", "", "pour nager, utilisez", "les boutons c.", "", "le bouton r fait", "remonter turok", "à la surface." },
      { "nadar", "", "para nadar, usa", "los botones c.", "", "el botón r hace que", "turok suba a", "la superficie." },
      { "nuotare", "", "per nuotare, usa", "i pulsanti c.", "", "il pulsante r fa", "risalire turok", "in superficie." },
      { "schwimmen", "", "um zu schwimmen drückst du", "die c knöpfe zum bewegen.", "", "mit dem knopf r",
        "befiehlst du turok", "aufzutauchen." } } },
    { 10004, {
      { "grimper", "", "grimpez la falaise", "avec les boutons c.", "", "essayez de regarder autour",
        "de vous avec le stick", "analogique, ou de sauter." },
      { "escalar", "", "escala el acantilado", "con los botones c.", "", "prueba a mirar alrededor",
        "con el stick analógico", "o a saltar." },
      { "arrampicarsi", "", "scala la parete", "con i pulsanti c.", "", "prova a guardarti intorno",
        "con lo stick analogico", "o a saltare giù." },
      { "klettern", "", "mit den c knöpfen kletterst", "du die klippen hinauf.", "", "versuche dich beim klettern",
        "umzusehen indem du den analog", "stick bewegst oder", "springe hinunter." } } },
    { 10005, {
      { "marcher", "", "traversez le tronc", "avec prudence.", "", "la croix directionnelle", "alterne marche et course." },
      { "andar", "", "cruza el tronco", "con cuidado.", "", "con la cruz de control", "alternas andar y correr." },
      { "camminare", "", "attraversa il tronco", "con cautela.", "", "con la croce direzionale",
        "alterni corsa e camminata." },
      { "gehen", "", "gehe vorsichtig über", "den stamm.", "", "mit dem steuerkreuz", "schaltest du zwischen gehen",
        "und laufen um." } } },
    { 10006, {
      { "saut en longueur", "", "gardez le bouton r", "enfoncé pour sauter", "plus loin." },
      { "salto largo", "", "mantén pulsado", "el botón r para", "saltar más lejos." },
      { "salto lungo", "", "tieni premuto", "il pulsante r per", "saltare più lontano." },
      { "weitsprung", "", "halte im laufen modus", "den knopf r gedrückt,", "um weiter zu springen." } } },
    { 10007, {
      { "bien joué,", "vous avez terminé", "l'entraînement", "du débutant.", "", "montez sur le téléporteur",
        "pour essayer le", "niveau intermédiaire." },
      { "bien hecho,", "has completado el nivel", "de entrenamiento", "de aprendiz.", "", "sube al teletransportador",
        "para probar el", "nivel intermedio." },
      { "ben fatto,", "hai completato il livello", "di addestramento", "per apprendisti.", "", "sali sul teletrasporto",
        "per provare il", "livello intermedio." },
      { "gut gemacht", "du hast das", "training für anfänger", "abgeschlossen.", "", "mit dem teleport",
        "gelangst du zum training", "für fortgeschrittene." } } },
    { 10009, {
      { "nager", "", "pour passer les portes,", "dirigez vous avec", "le stick analogique et", "utilisez les boutons c pour",
        "aller à gauche et à droite." },
      { "nadar", "", "para cruzar las puertas,", "dirígete con el", "stick analógico y usa", "los botones c para ir a",
        "izquierda y derecha." },
      { "nuotare", "", "per passare i cancelli,", "dirigiti con lo", "stick analogico e usa", "i pulsanti c per andare",
        "a sinistra e a destra." },
      { "schwimmen", "", "um durch die tore", "zu schwimmen, steuere", "mit dem analog stick und",
        "verwende die c knöpfe, um", "dich nach links und rechts", "zu bewegen." } } },
    { 10010, {
      { "saut avec élan", "", "attrapez la falaise", "en sautant par dessus", "le vide." },
      { "salto largo con carrera", "", "agárrate al acantilado", "saltando sobre", "el hueco." },
      { "salto lungo con rincorsa", "", "aggrappati alla parete", "saltando oltre", "il vuoto." },
      { "weitsprung aus dem lauf", "", "finde halt an den klippen", "indem du über den", "spalt im boden springst." } } },
    { 10011, {
      { "marcher", "", "traversez le pont", "de rondins avec prudence.", "", "regardez vers le bas", "en marchant,",
        "cela vous aidera." },
      { "andar", "", "cruza con cuidado", "el puente de troncos.", "", "prueba a mirar abajo", "mientras andas,",
        "te ayudará." },
      { "camminare", "", "attraversa con cautela", "il ponte di tronchi.", "", "prova a guardare in basso",
        "mentre cammini,", "ti aiuterà." },
      { "gehen", "", "gehe vorsichtig über", "die brücke aus baumstämmen.", "", "schau beim gehen", "nach unten um dir das",
        "überqueren leichter", "zu machen." } } },
    { 10012, {
      { "exercice de tir", "", "tirez sur les snipers", "avec les flèches", "pour faire apparaître", "les piliers." },
      { "práctica de tiro", "", "dispara flechas a los", "francotiradores para que", "aparezcan los pilares." },
      { "tiro al bersaglio", "", "usa le frecce per", "colpire i cecchini", "e far apparire", "i pilastri." },
      { "zielübungen", "", "schiesse mit den pfeilen", "auf die roboter", "damit die brücke", "erscheint." } } },
    { 10013, {
      { "bien joué,", "vous avez terminé", "l'entraînement", "intermédiaire.", "", "montez sur le téléporteur",
        "pour essayer le", "niveau avancé." },
      { "bien hecho,", "has completado el nivel", "de entrenamiento", "intermedio.", "", "sube al teletransportador",
        "para probar el", "nivel avanzado." },
      { "ben fatto,", "hai completato il livello", "di addestramento", "intermedio.", "", "sali sul teletrasporto",
        "per provare il", "livello avanzato." },
      { "gut gemacht", "du hast das", "training für fortgeschrittene", "abgeschlossen.", "", "mit dem teleporter",
        "gelangst du zum training", "training für profis." } } },
    { 10015, {
      { "plongée profonde", "", "nagez jusqu'au fond", "du bassin pour trouver", "le passage vers", "l'autre côté." },
      { "buceo profundo", "", "nada hasta el fondo", "del estanque para hallar", "el camino al", "otro lado." },
      { "immersione profonda", "", "nuota fino in fondo", "alla vasca per trovare", "la strada verso", "l'altro lato." },
      { "tauchen", "", "tauche bis zum grund", "des teichs, um den weg", "zur anderen seite", "zu finden." } } },
    { 10016, {
      { "sauter", "", "sautez sur la", "plateforme.", "", "regardez vers le bas", "en sautant", "pour vous guider." },
      { "saltar", "", "salta a la", "plataforma.", "", "prueba a mirar abajo", "al saltar", "para guiarte." },
      { "saltare", "", "salta sulla", "piattaforma.", "", "prova a guardare in basso", "mentre salti", "per orientarti." },
      { "springen", "", "springe auf die", "plattform.", "", "das geht leichter, wenn", "du während des sprungs nach",
        "unten siehst." } } },
    { 10017, {
      { "mode carte", "", "appuyez sur le bouton", "en haut à gauche pour", "activer la carte et", "trouver votre chemin",
        "dans les grottes." },
      { "modo mapa", "", "pulsa el botón superior", "izquierdo para activar", "el mapa y encontrar", "el camino por",
        "las cuevas." },
      { "modalità mappa", "", "premi il pulsante in alto", "a sinistra per attivare", "la mappa e trovare",
        "la strada attraverso", "le grotte." },
      { "kartenmodus", "", "drück den knopf r,", "um den kartenmodus zu", "aktivieren und den weg", "durch die höhlen",
        "zu finden." } } },
    { 10018, {
      { "saut en diagonale", "", "sautez en maintenant", "les boutons avancer et", "pas de côté pour faire",
        "un bond en diagonale.", "tournez en l'air avec", "le stick analogique." },
      { "salto diagonal", "", "pulsa saltar mientras", "mantienes adelante y", "lateral para saltar", "en diagonal. usa el",
        "stick analógico para", "girar en el aire." },
      { "salto diagonale", "", "premi salto tenendo", "premuti avanti e laterale", "per saltare in diagonale.",
        "usa lo stick analogico", "per girarti in aria." },
      { "diagonalsprung", "", "drücke den sprungknopf,", "und halte die c tasten", "vorwärts und links oder",
        "rechts gedrückt, um", "diagonal zu springen.", "mit dem analog stick kannst", "du dich in der luft drehen." } } },
    { 10019, {
      { "exercice de tir", "avancé", "", "tirez sur les snipers", "avec les flèches." },
      { "práctica de tiro", "avanzada", "", "usa las flechas contra", "los francotiradores." },
      { "tiro al bersaglio", "avanzato", "", "usa le frecce per", "colpire i cecchini." },
      { "zielübungen", "für fortgeschrittene", "", "schiesse mit den pfeilen", "auf die roboter." } } },
    { 10020, {
      { "activer les interrupteurs", "", "trouvez le bouton", "pour ouvrir la", "porte de rondins." },
      { "activar interruptores", "", "busca el botón", "para abrir la", "puerta de troncos." },
      { "attivare gli interruttori", "", "trova il pulsante", "per aprire il", "cancello di tronchi." },
      { "schalter aktivieren", "", "finde die schaltfläche", "zum öffnen des", "holztors." } } },
    { 10021, {
      { "", "bien joué,", "", "vous avez fait preuve", "d'un grand talent.", "", "bonne chasse." },
      { "", "bien hecho,", "", "está claro que", "tienes talento.", "", "buena caza." },
      { "", "ben fatto,", "", "hai dimostrato di", "essere molto abile.", "", "buona caccia." },
      { "", "gut gemacht", "", "du hast dein können", "unter beweis gestellt.", "", "waidmannsheil." } } },
};

/* The accented letters, by their Latin-1 code. The font has the German ones; the others are made of the plain letter. */
enum { GRAVE, ACUTE, CIRCUMFLEX, TILDE, CEDILLA, DRAWN };
static const struct { uint8_t code, letter, mark; } s_accent[] = {
    { 0xe0, 'a', GRAVE }, { 0xe1, 'a', ACUTE }, { 0xe2, 'a', CIRCUMFLEX }, { 0xe4, 'a', DRAWN }, { 0xe7, 'c', CEDILLA },
    { 0xe8, 'e', GRAVE }, { 0xe9, 'e', ACUTE }, { 0xea, 'e', CIRCUMFLEX }, { 0xec, 'i', GRAVE }, { 0xed, 'i', ACUTE },
    { 0xee, 'i', CIRCUMFLEX }, { 0xf1, 'n', TILDE }, { 0xf2, 'o', GRAVE }, { 0xf3, 'o', ACUTE }, { 0xf4, 'o', CIRCUMFLEX },
    { 0xf6, 'o', DRAWN }, { 0xf9, 'u', GRAVE }, { 0xfa, 'u', ACUTE }, { 0xfb, 'u', CIRCUMFLEX }, { 0xfc, 'u', DRAWN },
};
#define ACCENTS ((int) (sizeof s_accent / sizeof *s_accent))

/* The marks: three rows of pixels 2 to 9, four bits each. */
static const uint32_t s_mark[DRAWN][3] = {
    { 0x04fa0000, 0x004fa000, 0x0004f600 }, { 0x0000af40, 0x000af400, 0x006f4000 }, { 0x000ff000, 0x00affa00, 0x0af44fa0 },
    { 0x07ffa26f, 0xf62aff70, 0x00000000 }, { 0x0006f000, 0x0000af60, 0x0006f900 },
};

extern void *pFont[26];                                         /* onscrn.c: the letters */
extern unsigned char FontGermanA[], FontGermanO[], FontGermanU[], FontComma[];

/* Made at the first use and never changed: the renderer keeps a texture for the address. As in the font's own umlauts, the letter
 * is lowered from 16 rows to 12, here four rows into three; the mark is above it, or below. */
unsigned char *turokAccentGlyph(int c)
{
    static uint8_t s_glyph[ACCENTS + 1][128];
    static uint32_t s_made;
    int i, x, y, top, mark;
    uint8_t *g;
    for (i = 0; i < ACCENTS && s_accent[i].code != c; i++) {}
    g = s_glyph[i];
    if (c == '\'')
        memcpy(g, FontComma + 10 * 8, 6 * 8);                   /* the comma, ten rows up */
    else if (i == ACCENTS)
        return NULL;
    else if (s_accent[i].mark == DRAWN)
        return c == 0xe4 ? FontGermanA : c == 0xf6 ? FontGermanO : FontGermanU;
    else if (!(s_made >> i & 1)) {
        const uint8_t *letter = (const uint8_t *) pFont[s_accent[i].letter - 'a'];
        top = s_accent[i].mark == CEDILLA ? 0 : 4;
        mark = s_accent[i].mark == CEDILLA ? 12 : 0;
        for (y = 0; y < 12; y++)
            for (x = 0; x < 16; x++) {
                const uint8_t *p = letter + (y + y / 3) * 8 + x / 2;
                const int shift = x & 1 ? 0 : 4, part = y % 3 + 1;
                g[(top + y) * 8 + x / 2] |= (((p[0] >> shift & 15) * (4 - part) + (p[8] >> shift & 15) * part) / 4) << shift;
            }
        for (y = 0; y < 3; y++)
            for (x = 0; x < 4; x++)
                g[(mark + y) * 8 + 1 + x] |= (uint8_t) (s_mark[s_accent[i].mark][y] >> (24 - 8 * x));
        s_made |= 1u << i;
    }
    return g;
}

static const char *find(const char *en)
{
    int lo = 0, hi = ENTRIES;
    while (lo < hi) {
        const int mid = (lo + hi) / 2, c = strcmp(en, s_text[mid].en);
        if (!c) return s_text[mid].to[g_cfg_language - 1];
        if (c < 0) hi = mid; else lo = mid + 1;
    }
    return NULL;
}

char *turokText(const char *szText, int bAccents)
{
    static char s_line[64];
    const char *text;
    char digit = 0, *p;
    int i;
    if (!g_cfg_language || strlen(szText) >= sizeof s_line) return (char *) szText;
    if (!(text = find(szText))) {
        strcpy(s_line, szText);
        for (p = s_line; *p; p++)
            if (*p >= '0' && *p <= '9' && !digit) { digit = *p; *p = '0'; }
        if (!digit || !(text = find(s_line))) { text = szText; digit = 0; }
    }
    for (p = s_line; *text && p < s_line + sizeof s_line - 1; text++, p++) {
        *p = *text;
        if (digit && *p == '0') { *p = digit; digit = 0; }
        else if ((uint8_t) *p == 0xc3) *p = (char) (*++text | 0x40);        /* UTF-8, as in the tables above */
        if (!bAccents)
            for (i = 0; i < ACCENTS; i++)
                if ((uint8_t) *p == s_accent[i].code) *p = (char) s_accent[i].letter;
    }
    *p = 0;
    return s_line;
}

char **turokTrainingText(int nID)
{
    unsigned i;
    if (g_cfg_language)
        for (i = 0; i < sizeof s_training / sizeof *s_training; i++)
            if (s_training[i].id == nID) return (char **) s_training[i].line[g_cfg_language - 1];
    return NULL;
}
