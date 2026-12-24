// A with expression is judged as in an if statement: any nonzero value is true,
// and x is not true.
module test;
  bit [2:0] a;
  int cov, tot;

  covergroup cg;
    nonzero: coverpoint a {
      bins b[] = {[0:7]} with (item & 6);
    }
    unknown: coverpoint a {
      bins b[] = {[0:3]} with (1'bx);
      bins four = {4};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 1; c.sample();
    a = 2; c.sample();
    void'(c.nonzero.get_inst_coverage(cov, tot));
    $display("nonzero: %0d of %0d", cov, tot);
    void'(c.unknown.get_inst_coverage(cov, tot));
    $display("unknown: %0d of %0d", cov, tot);
  end
endmodule
