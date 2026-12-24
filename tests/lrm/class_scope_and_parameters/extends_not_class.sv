// 8.25: a type parameter used as a base class must resolve to a class.
module t;
  class D #(type P = int) extends P; endclass D#() d;
endmodule
