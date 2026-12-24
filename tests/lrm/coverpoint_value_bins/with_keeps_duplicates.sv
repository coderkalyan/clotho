// A with expression keeps duplicates and the order of the list: 3, 1, 3, 2 remain,
// giving <3,1>, <3,2>.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[2] = {3, 1, 3, 2, 8} with (item < 5);
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 3;
    c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
