// An x in the center gives bounds that are x, which is illegal in a constraint. The range is
// neither a wildcard nor one around 0 (11.4.13, 18.3).
module t;
  class C;
    rand int x;
    integer a;
    constraint c { x inside {[a +/- 1]}; }
  endclass

  C c;

  initial begin
    c = new;
    c.a = 'x;
    $display("returned %0d", c.randomize());
  end
endmodule
