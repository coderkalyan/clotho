// The data type of a coverpoint may be implicit: only a signing and a range.
module test;
  logic [3:0] u;
  int cov, tot;

  covergroup cg;
    signed [3:0] cp: coverpoint u {
      bins neg = {[-8:-1]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    u = 4'h3; c.sample(); show("3");
    u = 4'hC; c.sample(); show("C is -4");
  end
endmodule
