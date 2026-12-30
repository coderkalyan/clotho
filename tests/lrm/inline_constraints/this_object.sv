// In an inline block, this refers to the object that is randomized, not to the object whose
// method makes the call (18.7, 18.7.1).
module t;
  class C;
    rand bit [15:0] x;
    int lim = 100;
  endclass

  class D;
    int x = 5;
    int lim = 200;

    function int run(C c);
      return c.randomize() with { this.x == this.lim; };
    endfunction
  endclass

  C c;
  D d;
  int ret;

  initial begin
    c = new;
    d = new;
    ret = d.run(c);
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
