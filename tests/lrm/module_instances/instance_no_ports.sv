// 23.3.2: a module can be declared after its instantiation, and an instance of a
// module without ports has empty parentheses.
module top;
  logic v = 1'b0;
  leaf u();
  initial #2 $display("v=%b", v);
endmodule

module leaf;
  initial #1 $display("leaf runs");
endmodule
