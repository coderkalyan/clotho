// 11.4.13: range bounds need a type that has <= and >=; class handles have neither.
module top;
  class C;
    int v;
  endclass
  C x, y, z;
  bit r;
  initial r = x inside {[y:z]};
endmodule
