// 21.3.4.3, Table 21-7: the string of digits contains the point at any position,
// also first or last. A point without a digit is a matching failure.
module scan_point_at_edge;
  real a;
  integer code;
  initial begin
    code = $sscanf(".5", "%f", a);
    $display("first: %0d %f", code, a);
    code = $sscanf("5.", "%f", a);
    $display("last: %0d %f", code, a);
    a = 9.0;
    code = $sscanf(".", "%f", a);
    $display("alone: %0d %f", code, a);
  end
endmodule
