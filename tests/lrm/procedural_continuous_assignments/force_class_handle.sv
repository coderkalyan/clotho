// 10.6.2, 6.4: a class handle is singular, so a static handle variable can be forced.
class C;
  int x;
  function new(int n);
    x = n;
  endfunction
endclass

module top;
  C g;
  C h;

  initial begin
    g = new(2);
    h = new(1);
    force h = g;
    #1 $display("forced: %0d", h.x);
    g = new(3);
    #1 $display("g changed: %0d", h.x);
    h = null;
    #1 $display("written while forced: %0d", h.x);
  end
endmodule
