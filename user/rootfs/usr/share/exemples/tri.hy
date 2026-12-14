algorithme TriABulles
variables
    t : tableau[8] de entier
    i, j, temp : entier
    échange : booléen
début
    t[1] <- 42
    t[2] <- 7
    t[3] <- 19
    t[4] <- -3
    t[5] <- 100
    t[6] <- 0
    t[7] <- 7
    t[8] <- 64
    répéter
        échange <- faux
        pour i de 1 à 7 faire
            si t[i] > t[i + 1] alors
                temp <- t[i]
                t[i] <- t[i + 1]
                t[i + 1] <- temp
                échange <- vrai
            fin si
        fin pour
    jusqu'à non échange
    pour j de 1 à 8 faire
        écrire("t[", j, "] = ", t[j])
    fin pour
fin
