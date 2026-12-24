// All 2**64 values of a 64-bit coverpoint in two bins: each has 2**63.
module test;
  bit [63:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[2] = {[0:$]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 64'h7fff_ffff_ffff_ffff; c.sample(); show("last of bin 0");
    a = 64'h0000_0000_0000_0000; c.sample(); show("first of bin 0");
    a = 64'h8000_0000_0000_0000; c.sample(); show("first of bin 1");
  end
endmodule
