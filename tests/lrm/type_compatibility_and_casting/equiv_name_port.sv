// An implicit .name connection needs equivalent types, not the same bounds.
module sub(input logic [7:0] a);
endmodule
module top;
  logic [0:7] a = 8'h41;
  sub u(.a);
  initial #1 $display("a %h", u.a);
endmodule
