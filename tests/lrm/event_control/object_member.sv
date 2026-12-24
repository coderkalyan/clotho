// 9.4.2: an event on an object's member is a change of that member, through
// whichever handle it is written.
class Packet;
  int status;
  int other;
endclass

module top;
  Packet p = new;
  Packet h;

  always @(p.status) $display("change at %0d", $time);

  initial begin
    h = p;
    #1 p.other = 1;
    #1 p.status = 1;
    #1 p.status = 1;
    #1 h.status = 2;
  end
endmodule
