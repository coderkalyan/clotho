// 23.2.2.3, 23.3.3.2: an output with an explicit data type is a variable, which
// drives its x onto the net outside. The other two are undriven nets.
module child(output logic a, output wire logic b, output c);
endmodule

module top;
  wire wa, wb, wc;
  assign wa = 1'b1;
  assign wb = 1'b1;
  assign wc = 1'b1;
  child i(wa, wb, wc);

  initial #1 $display("%b %b %b", wa, wb, wc);
endmodule
