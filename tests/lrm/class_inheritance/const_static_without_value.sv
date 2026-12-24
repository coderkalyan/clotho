// 8.19: an instance constant, one without an initial value, cannot be static.
module t;
  class Base;
    static const int unused;
  endclass
endmodule
