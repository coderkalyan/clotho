// 21.3.4.3, Table 21-7: an e after the digits belongs to the field, so a character
// that cannot continue the exponent is a matching failure: nothing is assigned and
// no later conversion runs.
module scan_unfinished_exponent;
  real a;
  string rest;
  integer code;
  initial begin
    a = 7.0; rest = "old";
    code = $sscanf("1ex", "%f%s", a, rest);
    $display("letter: %0d %f %s", code, a, rest);
    a = 7.0; rest = "old";
    code = $sscanf("1e+ 3", "%f%s", a, rest);
    $display("blank after sign: %0d %f %s", code, a, rest);
  end
endmodule
