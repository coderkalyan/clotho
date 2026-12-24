// 9.4.2: an edge is detected only on the LSB, and a string has none. That an edge
// of a string is illegal, as 6.12 makes that of a real, is a ruling.
module top;
  string s = "ab";

  always @(posedge s) $display("change at %0d", $time);

  initial #1 s = "ac";
endmodule
