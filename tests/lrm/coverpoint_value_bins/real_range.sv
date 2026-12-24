// A range of a real coverpoint has every real value between its bounds, and the
// bounds themselves.
module test;
  real r;
  int cov, tot;

  covergroup cg;
    cp: coverpoint r {
      bins b = {[1.0:4.0]};
    }
  endgroup

  cg c;

  task check(real v);
    c = new;
    r = v;
    c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0.2f: %0d of %0d", v, cov, tot);
  endtask

  initial begin
    check(0.75);
    check(1.0);
    check(2.5);
    check(4.0);
    check(4.25);
  end
endmodule
