// this.lim has to be a member of the randomized object. The caller's lim is not used.
module t;
  class C;
    rand bit [15:0] x;
  endclass

  class D;
    int lim = 200;

    function int run(C c);
      return c.randomize() with { x == this.lim; };
    endfunction
  endclass

  C c;
  D d;
  initial begin
    c = new;
    d = new;
    $display("%0d", d.run(c));
  end
endmodule
