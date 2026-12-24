// 23.10.1: a defparam may not target another instance of its own loop generate block.
module leaf;
  parameter int P = 0;
endmodule
module top;
  for (genvar i = 0; i < 2; i++) begin : g
    leaf u();
    defparam g[1 - i].u.P = 5;
  end
endmodule
