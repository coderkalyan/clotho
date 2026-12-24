// 23.3.2.3: .name can connect nets of different types where Table 23-1 asks for no
// warning, as for an internal wand and an external wire.
module top;
  wire w;
  assign w = 1'b1;
  sub u(.w);
  initial #1 $display("w=%b", u.w);
endmodule

module sub(input wand w);
endmodule
