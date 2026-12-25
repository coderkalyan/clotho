// Table 21-7: a floating-point field has decimal digits only: no hexadecimal
// form, no underscore, no names such as inf.
module top;
  integer code;
  real r;
  string s;
  initial begin
    code = $sscanf("0x10", "%f%s", r, s); $display("%0d %f %s", code, r, s);
    code = $sscanf("1_5", "%f%s", r, s);  $display("%0d %f %s", code, r, s);
    code = $sscanf("inf", "%f", r);       $display("%0d", code);
    code = $sscanf("nan", "%f", r);       $display("%0d", code);
  end
endmodule
