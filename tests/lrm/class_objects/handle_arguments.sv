// 8.2: an argument copies the handle, not the object. The object is shared;
// the caller's variable changes only for output and inout.
class C;
  int x;
  function new(int x);
    this.x = x;
  endfunction
endclass

module top;
  C c, old;

  function automatic void by_input(C h);
    h.x = 2;
    h = new(3);
  endfunction

  function automatic void by_output(output C h);
    h = new(4);
  endfunction

  function automatic void by_inout(inout C h);
    h.x = h.x + 1;
    h = new(50);
  endfunction

  initial begin
    c = new(1);
    old = c;
    by_input(c);
    $display("input: x %0d, same object %0d", c.x, c == old);
    by_output(c);
    $display("output: x %0d, same object %0d", c.x, c == old);
    old = c;
    by_inout(c);
    $display("inout: x %0d, old object %0d", c.x, old.x);
  end
endmodule
