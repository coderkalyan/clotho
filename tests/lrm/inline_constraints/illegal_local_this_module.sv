// local::this is the object whose method makes the call. A call in a module has none.
module t;
  class C;
    rand bit [15:0] x;
    int lim = 100;
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize() with { x == local::this.lim; });
  end
endmodule
