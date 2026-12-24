// 21.3.4.3: shortreal and realtime are destinations too, and a value too large
// for a shortreal becomes +Inf in it.
module top;
  integer code;
  shortreal sr;
  realtime rt;
  initial begin
    code = $sscanf("1.5 -2.25", "%f %f", sr, rt);
    $display("%0d %f %f", code, sr, rt);
    code = $sscanf("1e40", "%f", sr);
    $display("%0d %0d %0d", code, sr > 0.0, sr == sr / 2.0);
  end
endmodule
