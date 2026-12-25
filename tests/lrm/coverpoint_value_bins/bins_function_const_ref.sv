// A function called in bins may have a const ref argument.
module test;
  bit [3:0] a;
  int cov, tot;

  function automatic int plus_one(const ref int n);
    return n + 1;
  endfunction

  covergroup cg (int n);
    cp: coverpoint a {
      bins b = {plus_one(n)};
    }
  endgroup

  cg c;

  initial begin
    c = new(4);
    a = 5;
    c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
