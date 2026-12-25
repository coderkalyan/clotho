// Bins may call a function that is not automatic, if it preserves no state, and
// it may read a parameter. They may also call a constant system function.
module test;
  localparam int FACTOR = 2;
  bit [3:0] a;
  int cov, tot;

  function int twice(int n);
    return FACTOR * n;
  endfunction

  covergroup cg;
    cp: coverpoint a {
      bins user = {twice(3)};
      bins sys = {$clog2(4)};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 3; c.sample(); show("3");
    a = 6; c.sample(); show("6");
    a = 2; c.sample(); show("2");
  end
endmodule
