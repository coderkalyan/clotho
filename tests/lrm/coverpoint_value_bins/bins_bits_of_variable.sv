// $bits of a variable of fixed size is a constant, so bins may use it although
// they may not use the variable.
module test;
  bit [2:0] a;
  bit [2:0] lim;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[] = {[0:7]} with (item < $bits(lim));
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 3; c.sample(); show("3");
    a = 2; c.sample(); show("2");
  end
endmodule
