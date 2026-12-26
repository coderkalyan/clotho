// A function in a constraint does not call constraint_mode() to change the constraints.
module t;
  class C;
    rand int x, y;
    constraint other { y < 100; }
    function int f(int v);
      this.other.constraint_mode(0);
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
