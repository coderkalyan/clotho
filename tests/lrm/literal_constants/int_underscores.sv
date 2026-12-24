// 5.7.1: underscores after the first character of the digits are ignored,
// including repeated and trailing ones, and after the single x of a decimal.
module t;
  initial begin
    $display("simple decimal %0d", 27_195_000);
    $display("binary %h", 16'b0011_0101_0001_1111);
    $display("repeated and trailing %h", 8'h5__a_);
    $display("decimal x %b", 8'dx_);
  end
endmodule
