// 23.10.1: a defparam in a generate block shall not change a parameter outside the block.
module leaf;
  parameter int P = 0;
endmodule
module top;
  leaf u();
  if (1) begin : g
    defparam u.P = 5;
  end
endmodule
