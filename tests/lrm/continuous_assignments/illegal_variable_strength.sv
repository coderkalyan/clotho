// Ruling on 10.3 (Syntax 10-1): an assignment to a variable has no drive strength.
module top;
  logic a, v;
  assign (strong1, pull0) v = a;
endmodule
