// 21.6 with 9.4.2: storing the converted value changes the real variable, which is an
// event for a process waiting on it.
module plusargs_wakes_event_control;
  real a = 1.0;
  integer code;
  initial begin
    @(a);
    $display("changed to %f", a);
  end
  initial begin
    #1 code = $value$plusargs("V=%f", a);
  end
endmodule
