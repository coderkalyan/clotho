// A function in a constraint preserves no state. This one counts its calls in a static variable.
module t;
  class C;
    rand int x;
    function int serial();
      static int n = 0;
      n++;
      return n;
    endfunction
    constraint c { x == serial(); }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
