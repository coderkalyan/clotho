// 9.4.2: an edge is detected only on the LSB, and an object handle has none. That
// an edge of a handle is illegal is a ruling.
class Packet;
  int status;
endclass

module top;
  Packet p;

  always @(posedge p) $display("change at %0d", $time);

  initial #1 p = new;
endmodule
