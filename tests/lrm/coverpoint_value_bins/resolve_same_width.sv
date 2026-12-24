// A bins value is cast to the coverpoint's type. The unsigned 4'hF becomes -1 in
// a signed 4-bit type, and as 4-bit values the two are equal under ==, so it is
// kept.
module test;
  bit signed [3:0] s;
  int cov, tot;

  covergroup cg;
    cp: coverpoint s {
      bins b = {4'hF};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    s = -1;
    c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
