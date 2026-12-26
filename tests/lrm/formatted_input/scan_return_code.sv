// 21.3.4.3: the result is the number of items matched and assigned, or -1 if the
// input ends before the first conversion or matching failure. An item that is not
// matched is not assigned.
module scan_return_code;
  real a, b;
  string s;
  integer code;
  initial begin
    a = 8.0; b = 9.0;
    code = $sscanf("1.5 abc", "%f %f", a, b);
    $display("second does not match: %0d %f %f", code, a, b);
    a = 8.0; b = 9.0;
    code = $sscanf("1.5", "%f %f", a, b);
    $display("input ends after first: %0d %f %f", code, a, b);
    a = 8.0;
    s = "";
    code = $sscanf(s, "%f", a);
    $display("empty: %0d %f", code, a);
    a = 8.0;
    s = "   ";
    code = $sscanf(s, "%f", a);
    $display("blank: %0d %f", code, a);
  end
endmodule
