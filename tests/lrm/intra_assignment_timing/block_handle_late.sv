// Blocking: the class handle in the target is evaluated after the delay.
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
    h.x = #5 src;
    $display("p=%0d q=%0d", p.x, q.x);
  end
  initial begin
    #2 h = q;
    src = 9;
  end
endmodule
