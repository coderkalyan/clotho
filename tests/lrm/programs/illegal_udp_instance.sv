// 24.3: a program shall not contain a UDP instance.
primitive inv(output y, input a);
  table
    0 : 1;
    1 : 0;
  endtable
endprimitive

module top;
endmodule

program p;
  logic a = 0;
  wire y;
  inv u1(y, a);
  initial #1;
endprogram
