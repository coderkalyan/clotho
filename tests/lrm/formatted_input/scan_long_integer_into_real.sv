// 21.3.4.3 with 5.7.1 and 6.12.1: an integer of any length is converted to real from
// its full value, and a based one is unsigned. Beyond the range of a real it is +Inf.
module scan_long_integer_into_real;
  real a;
  integer code;
  initial begin
    code = $sscanf("ffffffff", "%h", a);
    $display("32 ones: %0d %b", code, a == 4294967295.0);
    code = $sscanf("18446744073709551616", "%d", a);
    $display("2**64: %0d %b", code, a == 18446744073709551616.0);
    code = $sscanf({"1", {400{"0"}}}, "%d", a);
    $display("1e400: %0d %h", code, $realtobits(a));
  end
endmodule
