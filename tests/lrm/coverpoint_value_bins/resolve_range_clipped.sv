// A range is cut to the values the coverpoint's type can express: [6:10] is
// [6:7] in three bits.
module test;
  bit [2:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[] = {[6:10]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 0; c.sample(); show("0");
    a = 2; c.sample(); show("2");
    a = 7; c.sample(); show("7");
    a = 6; c.sample(); show("6");
  end
endmodule
