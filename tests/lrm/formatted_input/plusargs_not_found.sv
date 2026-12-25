// 21.6: if no plusarg matches, the function returns zero and the variable is not
// modified.
module plusargs_not_found;
  real a;
  integer code;
  initial begin
    a = 8.25;
    code = $value$plusargs("FREQ=%f", a);
    $display("%0d %f", code, a);
  end
endmodule
