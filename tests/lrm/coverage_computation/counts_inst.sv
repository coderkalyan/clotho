// 19.8: the two arguments of get_inst_coverage() receive the covered and the defined
// bins of the item; for a covergroup, of all its coverpoints and crosses.
module t;
  int va, vb;
  int c, n;
  real r;
  covergroup cg;
    a: coverpoint va { bins x[] = {[0:1]}; }
    b: coverpoint vb { bins y[] = {[0:2]}; }
    ab: cross a, b;
  endgroup
  cg g = new;
  initial begin
    g.sample();
    r = g.a.get_inst_coverage(c, n);
    $display("a %0d of %0d %0.2f", c, n, r);
    r = g.b.get_inst_coverage(c, n);
    $display("b %0d of %0d %0.2f", c, n, r);
    r = g.ab.get_inst_coverage(c, n);
    $display("ab %0d of %0d %0.2f", c, n, r);
    r = g.get_inst_coverage(c, n);
    $display("g %0d of %0d %0.2f", c, n, r);
  end
endmodule
