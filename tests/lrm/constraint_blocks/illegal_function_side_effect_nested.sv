// A function in a constraint has no side effects, also not through a function that it calls.
module t;
  class C;
    rand int x, y;
    int last;
    function void store(int v);
      last = v;
    endfunction
    function int f(int v);
      store(v);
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
