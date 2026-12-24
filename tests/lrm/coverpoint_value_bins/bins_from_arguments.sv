// Bins may use the covergroup's non-ref arguments. Each instance has the values
// its own constructor call passed, whatever the variables hold later.
module test;
  bit [3:0] a;
  int p, q;
  int cov, tot;

  covergroup cg (int lo, int hi);
    cp: coverpoint a {
      bins b[] = {[lo:hi]};
    }
  endgroup

  cg c1, c2;

  initial begin
    p = 2; q = 4;
    c1 = new(p, q);
    p = 8; q = 9;
    c2 = new(p, q);
    a = 3;
    c1.sample();
    c2.sample();
    void'(c1.cp.get_inst_coverage(cov, tot));
    $display("2 to 4: %0d of %0d", cov, tot);
    void'(c2.cp.get_inst_coverage(cov, tot));
    $display("8 to 9: %0d of %0d", cov, tot);
  end
endmodule
