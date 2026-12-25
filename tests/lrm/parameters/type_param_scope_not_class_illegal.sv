// 6.20.3: a type parameter used as a class scope prefix shall resolve to a class.
module top;
  parameter type C = int; typedef C::T B_t;
endmodule
