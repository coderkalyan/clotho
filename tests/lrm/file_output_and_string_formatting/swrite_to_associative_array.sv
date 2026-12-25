// An associative array cannot receive the string, although a dynamic array can.
module swrite_to_associative_array;
  byte a [int];
  initial $swrite(a, "1234");
endmodule
