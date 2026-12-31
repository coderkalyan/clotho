// A reduction over a state array that an expression picks (18.5.7.2): the array is the one
// that the state has at the call.
module t;
  class C;
    rand int n;
    bit first;
    int s[2] = '{1, 2}, u[2] = '{4, 5};
    constraint c { n == (first ? s : u).sum(); }
  endclass

  C c = new;
  int ret;

  initial begin
    ret = c.randomize();
    $display("%0d: %0d", ret, c.n);
    c.first = 1;
    ret = c.randomize();
    $display("%0d: %0d", ret, c.n);
  end
endmodule
