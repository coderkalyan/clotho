// A port declaration does not take the unpacked dimension of its variable.
module m(q); output q; logic q [0:1]; endmodule
