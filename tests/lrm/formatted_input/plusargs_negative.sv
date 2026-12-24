// 21.6: a negative value is not zero-padded. A real holds it as it is.
module plusargs_negative;
  real a;
  integer code;
  initial begin
    code = $value$plusargs("V=%f", a);
    $display("%b %f", code != 0, a);
  end
endmodule
