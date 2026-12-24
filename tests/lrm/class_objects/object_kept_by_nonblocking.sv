// 8.29, 10.4.2: a pending nonblocking assignment to a member keeps the object
// strongly reachable, so its weak references are not cleared, and the
// assignment reaches the object the handle named when it was scheduled. The
// garbage invites the simulator to reclaim memory meanwhile; no amount
// guarantees that it does.
class Junk;
  int data[1024];
endclass

class C;
  int x;
endclass

module top;
  C c, later;
  Junk junk;
  weak_reference #(C) w;
  initial begin
    c = new;
    w = new(c);
    c.x <= #20 7;
    c = new;
    repeat (10) begin
      #1;
      repeat (1000) junk = new;
    end
    later = w.get();
    $display("reachable %0d", later != null);
    if (later != null) $display("before %0d", later.x);
    #15;
    if (later != null) $display("after %0d, new object %0d", later.x, c.x);
  end
endmodule
