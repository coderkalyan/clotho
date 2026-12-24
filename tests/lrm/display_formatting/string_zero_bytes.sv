// %s prints nothing for the leading zeros of a vector, also when nothing else
// is in it, nor for the zeros that fill the end of an array of byte.
module top;
  byte b [0:4] = "hi";
  initial begin
    $display("vector [%s]", 16'h0);
    $display("empty literal [%s]", "");
    $display("array [%s]", b);
    $display("array width [%4s]", b);
  end
endmodule
