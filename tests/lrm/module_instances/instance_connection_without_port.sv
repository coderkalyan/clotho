// 23.3.2: port connections shall be provided only for modules defined with ports.
module top;
  logic v = 1'b0;
  leaf u(v);
  initial #2 $display("v=%b", v);
endmodule

module leaf;
  initial #1 $display("leaf runs");
endmodule
