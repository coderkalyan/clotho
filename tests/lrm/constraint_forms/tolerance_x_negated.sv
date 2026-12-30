// With an x in the center, a negated inside is no more satisfied than a plain one: the x is
// illegal in a constraint, and the negation of an x is x (11.4.7, 11.4.13, 18.3).
module t;
  class C;
    rand int x;
    integer a;
    constraint c { !(x inside {[a +/- 1]}); }
  endclass

  C c;

  initial begin
    c = new;
    c.a = 'x;
    $display("returned %0d", c.randomize());
  end
endmodule
