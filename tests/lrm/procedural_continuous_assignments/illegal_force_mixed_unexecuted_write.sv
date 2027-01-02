// 6.5, 10.6.2: a procedural assignment counts although it never executes.
module top;
  logic a = 1'b0;
  logic [1:0] v;
  assign v[0] = a;
  initial for (int i = 0; i < 0; i++) v[1] = 1'b1;
  initial force v = 2'b01; // illegal
endmodule
