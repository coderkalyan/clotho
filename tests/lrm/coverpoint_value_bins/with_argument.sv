// A with expression is evaluated for each instance as it is constructed, with
// that instance's arguments.
module test;
  bit [2:0] a;
  int n;
  int cov, tot;

  covergroup cg (int lim);
    cp: coverpoint a {
      bins b[] = {[0:7]} with (item < lim);
    }
  endgroup

  cg c3, c6;

  initial begin
    n = 3;
    c3 = new(n);
    n = 6;
    c6 = new(n);
    a = 4;
    c3.sample();
    c6.sample();
    void'(c3.cp.get_inst_coverage(cov, tot));
    $display("below 3: %0d of %0d", cov, tot);
    void'(c6.cp.get_inst_coverage(cov, tot));
    $display("below 6: %0d of %0d", cov, tot);
  end
endmodule
