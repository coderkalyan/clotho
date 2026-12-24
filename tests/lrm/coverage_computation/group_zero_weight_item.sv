// 19.8, 19.11: an item of weight 0 does not affect the covergroup's coverage, but has
// its own coverage, and its bins are in the covergroup's counts. An instance of weight 0
// has its own coverage too.
module t;
  int v;
  int c, n;
  real r;
  covergroup cg;
    a: coverpoint v { bins x[] = {[0:1]}; }
    b: coverpoint v { option.weight = 0; bins y[] = {[0:3]}; }
  endgroup
  covergroup cz;
    option.weight = 0;
    a: coverpoint v { bins x[] = {[0:1]}; }
  endgroup
  cg g = new;
  cz z = new;
  initial begin
    g.sample();
    z.sample();
    $display("b %0.2f", g.b.get_inst_coverage());
    r = g.get_inst_coverage(c, n);
    $display("g %0.2f", r);
    $display("bins %0d of %0d", c, n);
    $display("z %0.2f", z.get_inst_coverage());
  end
endmodule
