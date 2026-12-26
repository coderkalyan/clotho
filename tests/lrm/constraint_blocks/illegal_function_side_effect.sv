// A function in a constraint has no side effects. This one writes a property.
module t;
  class C;
    rand int x, y;
    int last;
    function int f(int v);
      last = v;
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
