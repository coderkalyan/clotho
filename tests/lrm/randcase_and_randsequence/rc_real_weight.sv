// 18.16, 6.11.1: weights are integral values. A real expression is none, even
// if its value is a whole number.
module top;
  int x;

  initial
    randcase 2.0 : x = 1; 1 : x = 2; endcase
endmodule
