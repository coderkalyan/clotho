// 6.18: the forward type before :: must resolve to a class.
module t;
  typedef F; typedef F::T a_t; typedef int F;
endmodule
