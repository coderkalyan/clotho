// Sampled values with x or z bits are in no automatic bin.
module test;
  logic [1:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a;
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 2'b0x; c.sample(); show("0x");
    a = 2'bz1; c.sample(); show("z1");
    a = 2'b01; c.sample(); show("01");
  end
endmodule
