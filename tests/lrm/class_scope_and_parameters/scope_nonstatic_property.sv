// 8.23: outside the class hierarchy, :: applies to static properties only.
class C;
  int v;
endclass

module t;
  initial C::v = 1;
endmodule
