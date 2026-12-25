// 20.6.2, 6.16: string is a dynamically sized data type.
module top;
  initial $display("%0d", $bits(string));
endmodule
