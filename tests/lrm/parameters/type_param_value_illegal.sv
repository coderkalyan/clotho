// 6.20.3: a type parameter can only be set to a data type.
module m #(type T = int);
endmodule
module top;
  m #(5) u();
endmodule
