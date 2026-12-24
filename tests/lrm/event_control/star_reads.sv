// 9.4.2.2, example 1: @(*) waits for a change of any net or variable that the
// right-hand side reads, and of no other.
module top;
  logic a = 0, b = 0, c = 0, d = 0, e = 0, g = 0;
  logic y;
  wire f;

  assign f = g;

  function logic myfunction(input logic x);
    return ~x;
  endfunction

  // f may or may not be seen to get its first value at time 0.
  always @(*) begin
    y = (a & b) | (c & d) | myfunction(f);
    if ($time > 0) $display("ran at %0d", $time);
  end

  initial begin
    #1 a = 1;
    #1 b = 1;
    #1 c = 1;
    #1 d = 1;
    #1 g = 1;  // changes f
    #1 e = 1;  // not read
  end
endmodule
