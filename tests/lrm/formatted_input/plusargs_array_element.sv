// 21.6: the value is stored in the variable provided, here one element of an array
// of real. The other elements keep their values.
module plusargs_array_element;
  real a [0:2];
  int i;
  integer code;
  initial begin
    a = '{7.0, 8.0, 9.0};
    i = 1;
    code = $value$plusargs("V=%f", a[i]);
    $display("%b %f %f %f", code != 0, a[0], a[1], a[2]);
  end
endmodule
