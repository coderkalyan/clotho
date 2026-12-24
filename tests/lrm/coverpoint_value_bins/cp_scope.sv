// Each coverpoint is a scope of its own, so two of them may use one bin name.
module test;
  bit [3:0] a, b;
  int cov, tot;

  covergroup cg;
    pa: coverpoint a {
      bins hit = {1};
    }
    pb: coverpoint b {
      bins hit = {2};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 1; b = 1;
    c.sample();
    void'(c.pa.get_inst_coverage(cov, tot));
    $display("pa: %0d of %0d", cov, tot);
    void'(c.pb.get_inst_coverage(cov, tot));
    $display("pb: %0d of %0d", cov, tot);
  end
endmodule
