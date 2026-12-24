// A string literal is an integral expression; "a" is the 8-bit value 97.
module test;
  int cov, tot;

  covergroup cg;
    bit [7:0] cp: coverpoint "a";
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
