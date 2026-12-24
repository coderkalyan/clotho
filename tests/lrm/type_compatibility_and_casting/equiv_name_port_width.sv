// An implicit .name connection of nonequivalent types is illegal, though .a(a) would be legal.
module sub(input logic [7:0] a);
endmodule
module top;
  logic [15:0] a;
  sub u(.a);
  initial $display("done");
endmodule
