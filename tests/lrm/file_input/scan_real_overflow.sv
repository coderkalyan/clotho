// 21.3.4.3: a value too large for a real destination becomes +Inf or -Inf. Only
// zero and the infinities equal their own half.
module top;
  integer code;
  real r;
  initial begin
    code = $sscanf("1e400", "%f", r);
    $display("%0d %0d %0d", code, r > 0.0, r == r / 2.0);
    code = $sscanf("-1e400", "%f", r);
    $display("%0d %0d %0d", code, r < 0.0, r == r / 2.0);
  end
endmodule
