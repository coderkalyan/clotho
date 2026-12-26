// 21.3.4.3 with 6.12: realtime is synonymous with real, and only %t scales and
// rounds to the timescale, so %f stores the number as written.
`timescale 10ns/10ns
module scan_realtime;
  realtime t;
  integer code;
  initial begin
    code = $sscanf("1.25", "%f", t);
    $display("%0d %f", code, t);
  end
endmodule
