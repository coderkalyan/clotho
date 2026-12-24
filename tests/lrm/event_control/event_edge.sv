// 9.4.2: an edge is detected only on the LSB, and a named event has none. That an
// edge of a named event is illegal is a ruling.
module top;
  event ev;

  always @(posedge ev) $display("event at %0d", $time);

  initial #1 -> ev;
endmodule
