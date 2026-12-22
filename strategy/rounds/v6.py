# tenth search, building: averages of stored predictions, traded the same four ways. usage: v6.py a+b+c ...
import sys, numpy as np, relearn as RL
from rounds.v5 import data, judge
if __name__ == "__main__":
    Z = data(); Z.pop("X")
    for n in sys.argv[1:]: judge(n, np.mean([np.load(f"{RL.D}/v5_{q}.npy") for q in n.split("+")], 0), Z)
