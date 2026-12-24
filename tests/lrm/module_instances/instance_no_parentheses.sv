// 23.3.2: the parentheses are required even when the module has no ports.
module top;
  logic v = 1'b0;
  leaf u;
  initial #2 $display("v=%b", v);
endmodule

module leaf;
  initial #1 $display("leaf runs");
endmodule
