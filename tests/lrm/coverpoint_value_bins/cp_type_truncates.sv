// A coverpoint declared with a 2-bit type has 2-bit values and four automatic
// bins, however wide its expression is.
module test;
  bit [3:0] w;
  int cov, tot;

  covergroup cg;
    bit [1:0] cp: coverpoint w;
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    w = 5; c.sample(); show("5 is 1");
    w = 1; c.sample(); show("1 is 1");
    w = 14; c.sample(); show("14 is 2");
  end
endmodule
