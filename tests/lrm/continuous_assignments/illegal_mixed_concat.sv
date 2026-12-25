// Ruling on A.8.5 and 10.3: a concatenation on the left-hand side cannot mix nets and variables.
module top;
  wire n;
  logic v;
  logic [1:0] a;
  assign {n, v} = a;
endmodule
