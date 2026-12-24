// A typedef can select a type from a class that is still an incomplete forward type.
module top;
  typedef C;
  typedef C::T c_t;
  c_t y;
  class C;
    typedef shortint T;
  endclass
  initial $display("bits %0d", $bits(y));
endmodule
