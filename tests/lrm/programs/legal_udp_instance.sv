// 24.3: a UDP instance, which a program may not contain, is legal in a module.
primitive inv(output y, input a);
  table
    0 : 1;
    1 : 0;
  endtable
endprimitive

module top;
  logic a = 0;
  wire y;
  inv u1(y, a);
  initial #1 $display("udp=%b", y);
endmodule
