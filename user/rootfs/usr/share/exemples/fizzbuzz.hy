algorithme FizzBuzz
variables
    i : entier
début
    pour i de 1 à 15 faire
        si i mod 15 = 0 alors
            écrire("FizzBuzz")
        sinon si i mod 3 = 0 alors
            écrire("Fizz")
        sinon si i mod 5 = 0 alors
            écrire("Buzz")
        sinon
            écrire(i)
        fin si
    fin pour
fin
