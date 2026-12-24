// 21.3.4.3: if a real destination is too small to hold the converted input, +Inf
// or -Inf is transferred. The item still counts as assigned.
module scan_overflow_real;
  real a, b;
  integer code;
  initial begin
    code = $sscanf("1e400 -1e400", "%f %f", a, b);
    $display("%0d %h %h", code, $realtobits(a), $realtobits(b));
  end
endmodule
