// Nonblocking: the class handle in the target is evaluated before the delay.
class C;
  int x = 0;
endclass
module t;
  C p, q, h;
  int src = 7;
  initial begin
    p = new;
    q = new;
    h = p;
    h.x <= #5 src;
    h = q;
    src = 9;
    #4 $display("t=4 p=%0d q=%0d", p.x, q.x);
    #2 $display("t=6 p=%0d q=%0d", p.x, q.x);
  end
endmodule
