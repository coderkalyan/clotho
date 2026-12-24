// A range whose left bound is the greater one has no values, so its bin is empty
// and left out of the coverage.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins none = {[5:3]};
      bins one = {1};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 4; c.sample(); show("4");
    a = 5; c.sample(); show("5");
    a = 1; c.sample(); show("1");
  end
endmodule
