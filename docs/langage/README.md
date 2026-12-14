# Le langage Hydrogen

Un langage simple, qui se lit comme l'algorithmique qu'on apprend en cours. On l'écrit en français, et il tourne directement dans Hydrogen :

```
hydrogen$ hy /usr/share/exemples/factorielle.hy
1! = 1
2! = 2
...
10! = 3628800
```

Les exemples sont dans `/usr/share/exemples/` : `bonjour`, `factorielle`, `fizzbuzz`, `tri`, `mystere` (un jeu), `erreur` et `division` (pour voir les messages d'erreur).

## Écrire ses programmes dans Hydrogen

Dans le bureau (`gui`), le bouton **Editeur** ouvre `/data/programme.hy` (ou `edit /chemin/fichier.hy`). Les flèches, Début, Fin, Suppr et Retour arrière servent à se déplacer et à corriger ; Entrée garde l'indentation de la ligne. **Ctrl+S** enregistre, **Ctrl+R** enregistre et lance le programme : sa sortie apparaît en bas, et pendant qu'il tourne, ce qu'on tape lui est envoyé ligne par ligne (pour `lire()`).

## Un programme

```
algorithme Bonjour
début
    écrire("Bonjour depuis Hydrogen !")
fin
```

Un programme commence par `algorithme` suivi d'un nom. Viennent ensuite ses fonctions, s'il en a, puis le programme principal entre `début` et `fin`.

Les accents sont facultatifs : `début` et `debut`, ou `répéter` et `repeter`, sont le même mot. Sur le clavier d'Hydrogen, é s'écrit e. Les mots-clés s'écrivent en minuscules ou en majuscules, au choix. Les noms de variables, eux, distinguent les majuscules.

Un commentaire commence par `//` et va jusqu'au bout de la ligne.

## Variables et types

```
variables
    i, j : entier
    nom : chaîne
    fini : booléen
    notes : tableau[10] de entier
début
    i <- 3
    nom <- "Ada"
    fini <- faux
    notes[1] <- 18
fin
```

| Type | Valeurs | Valeur de départ |
|---|---|---|
| `entier` | nombres entiers sur 64 bits | `0` |
| `booléen` | `vrai`, `faux` | `faux` |
| `chaîne` | du texte, entre guillemets | `""` |
| `tableau[n] de entier` | `n` entiers, numérotés de **1** à `n` | des `0` |

L'affectation s'écrit `<-`. On peut aussi écrire `←` ou `:=`.

Dans une chaîne, `\n` est un retour à la ligne, `\"` un guillemet et `\\` une barre oblique inverse.

## Calculs et comparaisons

| | |
|---|---|
| `+  -  *  /  mod` | entiers (`/` donne le quotient entier) |
| `+` | colle deux chaînes : `"Hydro" + "gen"` |
| `=  <>  <  <=  >  >=` | comparaisons d'entiers (`=` et `<>` marchent aussi pour les chaînes et les booléens) |
| `et  ou  non` | logique |

Pour coller un nombre à une chaîne, il faut le convertir : `"total : " + chaîne(n)`.

## Instructions

```
si note >= 10 alors
    écrire("reçu")
sinon si note >= 8 alors
    écrire("oral de rattrapage")
sinon
    écrire("refusé")
fin si

tant que n > 0 faire
    n <- n - 1
fin tant que

pour i de 1 à 10 faire
    écrire(i)
fin pour

pour i de 10 à 0 pas -2 faire
    écrire(i)
fin pour

répéter
    essai <- entier(lire())
jusqu'à essai = secret
```

## Fonctions et procédures

Une fonction renvoie une valeur avec `retourner`. Une procédure ne renvoie rien.

```
fonction carre(x : entier) : entier
début
    retourner x * x
fin

procedure saluer(nom : chaîne, fois : entier)
variables
    k : entier
début
    pour k de 1 à fois faire
        écrire("Salut ", nom)
    fin pour
fin
```

Une fonction doit être écrite avant l'endroit où on l'utilise. Elle peut s'appeler elle-même (récursivité). Elle ne voit que ses paramètres et ses propres variables.

## Fonctions prédéfinies

| | |
|---|---|
| `écrire(a, b, ...)` | affiche les valeurs à la suite, puis va à la ligne |
| `lire()` | lit une ligne tapée au clavier (une `chaîne`) |
| `entier(texte)` | convertit `"42"` en `42` |
| `chaîne(nombre)` | convertit `42` en `"42"` |
| `longueur(texte)` | nombre d'octets de la chaîne |

## Les erreurs

Une erreur dans le texte est signalée avant de lancer le programme, avec la ligne et la colonne :

```
/usr/share/exemples/erreur.hy: ligne 7, colonne 12 : nom inconnu 'totl'
```

Une erreur pendant l'exécution arrête le programme et donne la ligne :

```
erreur ligne 9 : division par zero
```

Il y a aussi les erreurs d'indice hors du tableau, de texte qui n'est pas un nombre, de récursion infinie, et de fonction terminée sans `retourner`. `hy` se termine alors avec le code 1.

Les messages n'ont pas d'accents, parce que la police d'Hydrogen n'en a pas encore.

## Comment ça marche

`hy` compile le texte en une seule passe vers un petit bytecode (HVM), en vérifiant les types au passage, puis l'exécute. Le même code tourne sur le PC pour les tests et dans Hydrogen. Les détails sont dans l'ADR 0012 (`docs/adr/0012-hydrogen-language.md`) et dans `lang/hl.c`.

## Pas encore là

- les nombres à virgule (`réel`) ;
- les tableaux de chaînes, les tableaux en paramètre ;
- arrêter un programme qui tourne en boucle depuis l'éditeur ;
- la compilation en code machine.
