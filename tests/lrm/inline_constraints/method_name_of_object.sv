// A plain name in the block that is a method of the object's class calls it, also where the
// caller has a variable of the name (13.5.5, 18.5.11, 18.7).
module t;
  class C;
    rand int n;
    function int lim();
      return 7;
    endfunction
  endclass
  C c;
  int lim = 5;
  int ret;
  initial begin
    c = new;
    ret = c.randomize() with { n == lim; };
    $display("%0d, %0d", ret, c.n);
  end
endmodule
