// Empty brackets make one bin for each value of the list, and one only for a
// value specified more than once: 1 to 6 and 8.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[] = {[1:4], [3:6], 5, 8};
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
    a = 8; c.sample(); show("8");
  end
endmodule
