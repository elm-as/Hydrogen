algorithme NombreMystere
// Devinez le nombre entre 1 et 100.
variables
    secret, essai, coups : entier
début
    secret <- 42
    coups <- 0
    écrire("Devinez le nombre (entre 1 et 100) :")
    répéter
        essai <- entier(lire())
        coups <- coups + 1
        si essai < secret alors
            écrire("Plus grand !")
        sinon si essai > secret alors
            écrire("Plus petit !")
        fin si
    jusqu'à essai = secret
    écrire("Bravo, trouve en " + chaine(coups) + " coups.")
fin
