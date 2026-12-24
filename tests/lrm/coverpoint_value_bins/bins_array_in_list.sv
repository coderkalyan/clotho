// An unpacked array in a list stands for its elements in index order: the lists
// are 7, 1, 3, 8 and 7, 1, 3, 4, and the latter gives <7,1>, <3,4>.
module test;
  localparam int V[3] = '{7, 1, 3};
  bit [3:0] a;
  int cov, tot;

  covergroup cg (int vals[3]);
    open: coverpoint a {
      bins b[] = {vals, 8};
    }
    fixed: coverpoint a {
      bins b[2] = {vals, 4};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.open.get_inst_coverage(cov, tot));
    $display("%s: open %0d of %0d", what, cov, tot);
    void'(c.fixed.get_inst_coverage(cov, tot));
    $display("%s: fixed %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new(V);
    a = 7; c.sample(); show("7");
    a = 1; c.sample(); show("1");
    a = 3; c.sample(); show("3");
  end
endmodule
