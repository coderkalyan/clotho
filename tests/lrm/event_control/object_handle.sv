// 9.4.2: an event on a handle is a write of a different handle. The object's
// contents do not matter.
class Packet;
  int status;
endclass

module top;
  Packet p = new;
  Packet q = new;

  always @(p) $display("change at %0d", $time);

  initial begin
    #1 p.status = 1;  // changes the object, not the handle
    q.status = 1;
    #1 p = p;         // same handle
    #1 p = q;         // another object with equal contents
    #1 p = null;
    #1 p = null;
    #1 p = q;
  end
endmodule
