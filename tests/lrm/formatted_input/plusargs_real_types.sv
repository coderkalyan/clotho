// 21.6 with 6.12: the converted value is stored in the variable provided, be it a
// shortreal (a C float) or a realtime (synonymous with real, so not rounded to the
// timescale).
`timescale 10ns/10ns
module plusargs_real_types;
  shortreal s;
  realtime t;
  integer code;
  initial begin
    code = $value$plusargs("V=%f", s);
    $display("shortreal: %b %f", code != 0, s);
    code = $value$plusargs("V=%f", t);
    $display("realtime: %b %f", code != 0, t);
  end
endmodule
