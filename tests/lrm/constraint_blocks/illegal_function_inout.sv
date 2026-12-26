// A function in a constraint has no inout argument, even if it leaves the argument alone.
module t;
  class C;
    rand int x;
    int n;
    function int f(inout int v);
      return v;
    endfunction
    constraint c { x == f(n); }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
