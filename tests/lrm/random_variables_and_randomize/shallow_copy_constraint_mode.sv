// 8.12: a shallow copy copies the constraint_mode status, after which the two
// objects are independent.
class C;
  rand bit [7:0] x, y;
  constraint kx { x < 10; }
  constraint ky { y < 10; }
endclass

module top;
  C p = new;
  C q;

  function void show(string tag, C o);
    $display("%s kx=%0d ky=%0d", tag, o.kx.constraint_mode(),
             o.ky.constraint_mode());
  endfunction

  initial begin
    p.ky.constraint_mode(0);
    q = new p;
    show("copy", q);
    p.ky.constraint_mode(1);
    show("original", p);
    show("copy", q);
  end
endmodule
