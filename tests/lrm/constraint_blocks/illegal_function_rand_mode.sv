// A function in a constraint does not call rand_mode() to change which variables are random.
module t;
  class C;
    rand int x, y, z;
    function int f(int v);
      this.z.rand_mode(0);
      return v;
    endfunction
    constraint c { x == f(y); }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
