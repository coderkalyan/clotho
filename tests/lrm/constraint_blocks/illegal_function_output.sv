// A function in a constraint has no output argument.
module t;
  class C;
    rand int x, y;
    int o;
    function int f(int v, output int w);
      w = v;
      return v;
    endfunction
    constraint c { x == f(y, o); }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
