// The type that bins are cut to is the coverpoint's declared type, not that of
// its expression: [2:5] is [2:3] in two bits.
module test;
  bit [3:0] w;
  int cov, tot;

  covergroup cg;
    bit [1:0] cp: coverpoint w {
      bins b[] = {[2:5]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    w = 4; c.sample(); show("4 is 0");
    w = 7; c.sample(); show("7 is 3");
  end
endmodule
