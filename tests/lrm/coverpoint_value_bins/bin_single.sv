// Without brackets, one bin holds every value and range of the list, and not the
// values between them.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b = {[0:3], 6};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 5; c.sample(); show("5");
    a = 6; c.sample(); show("6");
  end
endmodule
