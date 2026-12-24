// 23.5, 23.10.2.1: an extern declaration may give a parameter another default value than the
// module. The one in the module definition applies.
extern module sub #(parameter int P = 1) (input logic a);

module top;
  sub u(1'b1);
endmodule

module sub #(parameter int P = 2) (input logic a);
  initial #1 $display("P=%0d", P);
endmodule
