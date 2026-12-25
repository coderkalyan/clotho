// A variable declaration cannot select a type from an incomplete forward type.
module top;
  typedef C;
  C::T x;
  class C;
    typedef shortint T;
  endclass
  initial $display("done");
endmodule
