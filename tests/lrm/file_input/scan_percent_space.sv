// 21.3.4.3: white space leading a field is ignored for every descriptor but c,
// and % is one of the descriptors of Table 21-7.
module top;
  integer code, a, b;
  initial begin
    a = 99; b = 99;
    code = $sscanf("50 %7", "%d%%%d", a, b);
    $display("%0d %0d %0d", code, a, b);
  end
endmodule
