// 23.10.1: a module instantiated under a generate block may not set a parameter outside the block.
module leaf;
  parameter int P = 0;
endmodule
module setter;
  defparam top.u.P = 1;
endmodule
module top;
  leaf u();
  if (1) begin : g
    setter s();
  end
endmodule
