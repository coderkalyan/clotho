// 9.4.2.1: any one event of a list triggers, whether "or" or a comma separates
// them, also when the logical OR of the values does not change.
module top;
  logic a = 0, b = 0, d = 0;
  wire c;

  assign c = d;

  // c may or may not be seen to get its first value at time 0.
  always @(a or b, c) if ($time > 0) $display("event at %0d", $time);

  initial begin
    #1 a = 1;
    #1 b = 1;
    #1 d = 1;
  end
endmodule
