// A plain name in the block is the member of the object's class with that name, whatever
// kind of member it is, and a constraint block is not an operand (18.7, 18.7.1).
module t;
  class C;
    rand int n;
    constraint lim { n < 100; }
  endclass
  C c;
  int lim = 5;
  initial begin
    c = new;
    $display("%0d", c.randomize() with { n == lim; });
  end
endmodule
