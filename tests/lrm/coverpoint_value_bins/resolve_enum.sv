// Enumeration values are compared as values of their base type: an enum
// coverpoint may have bins for numbers without a name, and an integral
// coverpoint may have bins for named constants.
module test;
  typedef enum bit [1:0] {OFF = 0, FULL = 3} level_t;
  level_t e;
  bit [3:0] v;
  int cov, tot;

  covergroup cg;
    pe: coverpoint e {
      bins b[] = {[0:3]};
    }
    pv: coverpoint v {
      bins full = {FULL};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    e = level_t'(2);
    v = 3;
    c.sample();
    void'(c.pe.get_inst_coverage(cov, tot));
    $display("enum: %0d of %0d", cov, tot);
    void'(c.pv.get_inst_coverage(cov, tot));
    $display("integral: %0d of %0d", cov, tot);
  end
endmodule
