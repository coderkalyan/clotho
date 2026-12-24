// 6.20.6: the members of a const object can be written.
class C;
  int x;
  function new(int x);
    this.x = x;
  endfunction
endclass

module top;
  const C c = new(5);
  initial begin
    $display("x %0d", c.x);
    c.x = 6;
    $display("x %0d", c.x);
  end
endmodule
