// A constraint that has no variable but the argument still has to hold: a successful call never
// gives an odd x (18.3, 18.5.11). How often the call fails is left open, so it is not printed.
module t;
  class C;
    rand bit [3:0] x;
    function bit is_even(bit [3:0] v);
      return v % 2 == 0;
    endfunction
    constraint c { is_even(x); }
  endclass

  C c;
  bit odd;

  initial begin
    c = new;
    repeat (1000)
      if (c.randomize() == 1 && c.x[0]) odd = 1;
    $display("odd value accepted: %b", odd);
  end
endmodule
