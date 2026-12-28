// A plain name in the block that is a type of the object's class is that type, also where
// the caller has a variable of the name (18.7, 18.7.1).
module t;
  class C;
    rand int n;
    typedef byte lim;
  endclass
  C c;
  int lim = 5;
  initial begin
    c = new;
    $display("%0d", c.randomize() with { n == lim; });
  end
endmodule
