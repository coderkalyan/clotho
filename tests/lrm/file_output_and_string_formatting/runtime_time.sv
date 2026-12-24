// %t in a format known only at run time scales the argument from the time unit of the
// module to the unit set by $timeformat: 3 us is 3000 ns.
module runtime_time;
  timeunit 1us;
  timeprecision 1ns;
  string fmt, s;

  initial begin
    $timeformat(-9, 0, " ns", 0);
    fmt = "%t";
    #3 $sformat(s, fmt, $time);
    $display("[%s]", s);
  end
endmodule
