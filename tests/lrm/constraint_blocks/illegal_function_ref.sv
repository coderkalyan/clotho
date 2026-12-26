// A function in a constraint has no ref argument without const, even if it only reads it.
module t;
  class C;
    rand int x, y;
    function int f(ref int v);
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
