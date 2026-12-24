// 24.3: a program shall not contain a primitive instance.
module top;
endmodule

program p;
  logic a = 0;
  wire y;
  not g1(y, a);
  initial #1;
endprogram
