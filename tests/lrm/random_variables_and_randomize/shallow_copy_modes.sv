// 8.12: a shallow copy copies the rand_mode status, after which the two objects
// are independent.
class C;
  rand bit [7:0] x, y;
endclass

module top;
  C p = new;
  C q;

  function void show(string tag, C o);
    $display("%s x=%0d y=%0d", tag, o.x.rand_mode(), o.y.rand_mode());
  endfunction

  initial begin
    p.x.rand_mode(0);
    q = new p;
    show("copy", q);
    p.x.rand_mode(1);
    show("original", p);
    show("copy", q);
  end
endmodule
