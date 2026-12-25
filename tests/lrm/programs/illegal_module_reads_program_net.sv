// 24.3: a program net is a program signal too, and a module's continuous
// assignment shall not read it.
module top;
  wire [7:0] y;
  assign y = u.w;
  p u();
endmodule

program p;
  wire [7:0] w;
  assign w = 6;
  initial #2;
endprogram
