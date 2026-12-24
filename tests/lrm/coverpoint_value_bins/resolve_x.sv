// A single value with an x bit is a bin of a 4-state coverpoint, matched by ===:
// only a sample with x in the same place counts. A 2-state coverpoint drops the
// value; its x does not become 0. A range with x in a bound is always dropped.
module test;
  logic [3:0] a;
  int cov, tot;

  covergroup cg;
    four: coverpoint a {
      bins b[] = {4'b100x, 5};
    }
    bit [3:0] two: coverpoint a {
      bins b[] = {4'b100x, 5};
    }
    range: coverpoint a {
      bins b[] = {[4'b000x:4'b0011], 5};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.four.get_inst_coverage(cov, tot));
    $display("%s: 4-state %0d of %0d", what, cov, tot);
    void'(c.two.get_inst_coverage(cov, tot));
    $display("%s: 2-state %0d of %0d", what, cov, tot);
    void'(c.range.get_inst_coverage(cov, tot));
    $display("%s: range %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 8; c.sample(); show("8");
    a = 9; c.sample(); show("9");
    a = 2; c.sample(); show("2");
    a = 4'b100x; c.sample(); show("100x");
    a = 5; c.sample(); show("5");
  end
endmodule
