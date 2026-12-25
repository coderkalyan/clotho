// 21.3.4.3: a floating-point field read with * is skipped as a whole.
module top;
  integer code, a;
  initial begin
    code = $sscanf("1.5e1 6", "%*f %d", a);
    $display("%0d %0d", code, a);
  end
endmodule
