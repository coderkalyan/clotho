// 8.11: a property initializer is not among the places where this may be used.
class C;
  int x;
  C self = this;
endclass

module top;
  C c;
endmodule
