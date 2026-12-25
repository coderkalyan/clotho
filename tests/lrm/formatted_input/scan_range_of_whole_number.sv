// 21.3.4.3: whether a number is too large or too small for a real depends on its
// value, digits and exponent together, not on the exponent or its sign alone.
module scan_range_of_whole_number;
  real a;
  integer code;
  initial begin
    a = 7.0;
    code = $sscanf({"1", {400{"0"}}}, "%f", a);
    $display("1e400 without exponent: %0d %h", code, $realtobits(a));
    a = 7.0;
    code = $sscanf({"1", {400{"0"}}, "e-5"}, "%f", a);
    $display("1e395, negative exponent: %0d %h", code, $realtobits(a));
    a = 7.0;
    code = $sscanf({"0.", {400{"0"}}, "1e5"}, "%f", a);
    $display("1e-396, positive exponent: %0d %h", code, $realtobits(a));
    a = 7.0;
    code = $sscanf("1e-4294967297", "%f", a);
    $display("long negative exponent: %0d %h", code, $realtobits(a));
    a = 7.0;
    code = $sscanf("0e4294967297", "%f", a);
    $display("zero, long exponent: %0d %h", code, $realtobits(a));
  end
endmodule
