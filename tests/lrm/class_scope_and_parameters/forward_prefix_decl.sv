// 6.18: a declaration cannot select its type from an incomplete class.
module t;
  typedef C;
  C::T x;
  class C;
    typedef int T;
  endclass
endmodule
