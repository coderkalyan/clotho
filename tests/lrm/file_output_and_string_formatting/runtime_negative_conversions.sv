// With a format known only at run time, a negative integer under a real format keeps its
// sign, and a negative real under %d is rounded to the nearest integer.
module runtime_negative_conversions;
  string fmt, s;
  integer i;
  real r;

  initial begin
    i = -7;
    r = -3.7;
    fmt = "%g|%f";
    $sformat(s, fmt, i, i);
    $display("integer [%s]", s);
    fmt = "%0d";
    $sformat(s, fmt, r);
    $display("real [%s]", s);
  end
endmodule
