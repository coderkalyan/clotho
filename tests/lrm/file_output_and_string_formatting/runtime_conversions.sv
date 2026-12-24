// With a format known only at run time, a real under %d and an integer under %f are
// converted, as an assignment would convert them.
module runtime_conversions;
  string fmt, s;

  initial begin
    fmt = "%0d";
    $sformat(s, fmt, 2.5);
    $display("real [%s]", s);
    fmt = "%f";
    $sformat(s, fmt, 3);
    $display("integer [%s]", s);
  end
endmodule
