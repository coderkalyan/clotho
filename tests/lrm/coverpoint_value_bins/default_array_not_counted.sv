// An array of default bins, one per value, is left out of the coverage too.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins one = {1};
      bins rest[] = default;
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 7; c.sample(); show("7");
    a = 1; c.sample(); show("1");
  end
endmodule
