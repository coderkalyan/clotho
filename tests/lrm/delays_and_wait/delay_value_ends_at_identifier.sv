// A.2.2.3: an unparenthesized delay value ends with the identifier. What follows
// starts the delayed statement, even where it could continue an expression.
`timescale 1ns/1ns
module top;
  int d = 2, n = 0;
  event ev;
  always @(ev) $display("event at %0d", $time);
  initial begin
    #d ++n;
    $display("d=%0d n=%0d at %0d", d, n, $time);
    #d -> ev;
  end
endmodule
