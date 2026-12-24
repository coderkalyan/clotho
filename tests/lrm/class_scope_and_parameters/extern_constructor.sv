// 8.24: a constructor can be declared out of block.
package p;
  class B;
    int b;
    function new(int x);
      b = x;
    endfunction
  endclass

  class C extends B;
    int c = 5;
    int d;
    extern function new(int x, int y = 8);
  endclass

  function C::new(int x, int y);
    super.new(x + 1);
    d = c + y;
  endfunction : new
endpackage

module t;
  p::C o = new(1);
  p::C q = new(2, 1);
  initial begin
    $display("%0d %0d %0d", o.b, o.c, o.d);
    $display("%0d %0d %0d", q.b, q.c, q.d);
  end
endmodule
