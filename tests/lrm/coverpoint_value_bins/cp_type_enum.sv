// A coverpoint may be declared with the enumerated type of its expression, or
// with an integral type. The latter has a bin for every value, named or not.
module test;
  typedef enum {RED, GREEN, BLUE} color_t;
  color_t e;
  int cov, tot;

  covergroup cg;
    color_t pe: coverpoint e {
      bins g = {GREEN};
    }
    bit [1:0] pb: coverpoint e;
  endgroup

  cg c;

  task show(string what);
    void'(c.pe.get_inst_coverage(cov, tot));
    $display("%s: enum %0d of %0d", what, cov, tot);
    void'(c.pb.get_inst_coverage(cov, tot));
    $display("%s: bits %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    e = color_t'(3); c.sample(); show("3");
    e = GREEN; c.sample(); show("GREEN");
  end
endmodule
