// 20.7, 6.16: $dimensions of a string is not a constant expression, though the
// number is always 1: string is not a fixed-size type.
module top;
  string s;
  localparam int N = $dimensions(s);
endmodule
