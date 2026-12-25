// A range with no value the coverpoint's type can express takes no part in the
// bins: [8:12] is not [0:4] in three bits.
module test;
  bit [2:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[] = {[8:12], 6};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 2; c.sample(); show("2");
    a = 7; c.sample(); show("7");
    a = 6; c.sample(); show("6");
  end
endmodule
