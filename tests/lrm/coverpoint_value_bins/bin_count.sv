// A bin's count goes up once each time the coverpoint matches one of its values:
// by one for a value listed twice, and by one for each different value.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      option.at_least = 2;
      bins b = {[1:3], 2};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 2; c.sample(); show("one sample");
    a = 3; c.sample(); show("two samples");
  end
endmodule
