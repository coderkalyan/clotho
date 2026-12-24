// With two literal operands, == and < are the operators for integral types:
// the values are right justified and "\0" characters count.
module t;
  initial begin
    $display("%b", "b" < "aa");
    $display("%b", "a\0" == "a");
  end
endmodule
