// 9.4.2, example @(p.status): when p is given another object, the wait is for
// that object's status. It is an event at once only if the status differs.
class Packet;
  int status;
endclass

module top;
  Packet p = new;
  Packet q = new;
  Packet r = new;
  Packet old;

  always @(p.status) $display("change at %0d", $time);

  initial begin
    old = p;
    r.status = 5;
    #1 p = q;           // equal status
    #1 old.status = 7;  // no longer p's object
    #1 q.status = 8;
    #1 p = r;           // 8 to 5
  end
endmodule
