// 21.3.4.3, Table 21-7: a floating-point number is made of digits. The words inf
// and nan, which C accepts, are a matching failure and assign nothing.
module scan_c_inf_nan;
  real a;
  integer code;
  initial begin
    a = 9.0;
    code = $sscanf("inf", "%f", a);
    $display("inf: %0d %f", code, a);
    a = 9.0;
    code = $sscanf("nan", "%f", a);
    $display("nan: %0d %f", code, a);
  end
endmodule
