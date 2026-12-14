algorithme Factorielle

fonction fact(n : entier) : entier
début
    si n <= 1 alors
        retourner 1
    fin si
    retourner n * fact(n - 1)
fin

variables
    i : entier
début
    pour i de 1 à 10 faire
        écrire(i, "! = ", fact(i))
    fin pour
fin
