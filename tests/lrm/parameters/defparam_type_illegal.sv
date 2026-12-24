// 6.20.3: a defparam shall not override a type parameter.
module leaf;
  parameter type T = byte;
endmodule
module top;
  typedef int int_t;
  leaf u();
  defparam u.T = int_t;
endmodule
