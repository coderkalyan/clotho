// A sampled value with an x bit is none of the values 0 to 15.
module test;
  logic [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins one = {1};
      bins any = {[0:15]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 4'bx001; c.sample(); show("x001");
    a = 4'b0001; c.sample(); show("0001");
  end
endmodule
