// %t in a format known only at run time keeps the fraction of a real argument, and follows
// the digits, suffix and width set by $timeformat.
module runtime_real_time;
  timeunit 1ns;
  timeprecision 1ps;
  string fmt, s;

  initial begin
    $timeformat(-9, 3, " ns", 12);
    fmt = "%t";
    #2.5 $sformat(s, fmt, $realtime);
    $display("[%s]", s);
  end
endmodule
