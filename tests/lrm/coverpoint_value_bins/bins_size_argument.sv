// The number of bins in the brackets may be an argument of the covergroup.
module test;
  bit [2:0] a;
  int cov, tot;

  covergroup cg (int n);
    cp: coverpoint a {
      bins b[n] = {[0:7]};
    }
  endgroup

  cg c2, c4;

  initial begin
    c2 = new(2);
    c4 = new(4);
    a = 0; c2.sample(); c4.sample();
    a = 3; c2.sample(); c4.sample();
    void'(c2.cp.get_inst_coverage(cov, tot));
    $display("n=2: %0d of %0d", cov, tot);
    void'(c4.cp.get_inst_coverage(cov, tot));
    $display("n=4: %0d of %0d", cov, tot);
  end
endmodule
