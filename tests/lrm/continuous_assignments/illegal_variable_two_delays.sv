// An assignment to a variable takes a single delay.
module top;
  logic a, v;
  assign #(2, 3) v = a;
endmodule
