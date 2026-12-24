// The elements of a set expression are distributed over a fixed number of bins in
// their order, duplicates included: <7,1>, <3,4,7>.
module test;
  localparam int V[5] = '{7, 1, 3, 4, 7};
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[2] = V;
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 7;
    c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
