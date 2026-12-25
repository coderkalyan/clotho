// 21.3.4.3 with 9.4.2: the scan changes the value of the real variable, which is
// an event for a process waiting on it.
module scan_wakes_event_control;
  real a = 1.0;
  integer code;
  initial begin
    @(a);
    $display("changed to %f", a);
  end
  initial begin
    #1 code = $sscanf("2.5", "%f", a);
  end
endmodule
