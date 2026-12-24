// 19.11.1: ignored values are removed from the automatic bins; a bin emptied that way is
// not in the denominator, one that keeps a value is.
module t;
  bit [2:0] b;
  int c, n;
  real r;
  covergroup ct;
    cp: coverpoint b {
      option.auto_bin_max = 4;
      ignore_bins ig = {[0:1], [5:6]};
    }
  endgroup
  ct g = new;
  task hit(bit [2:0] x);
    b = x;
    g.sample();
    r = g.cp.get_inst_coverage(c, n);
    $display("%0d: %0d of %0d %0.2f", x, c, n, r);
  endtask
  initial begin
    hit(1);
    hit(5);
    hit(4);
    hit(3);
    hit(7);
  end
endmodule
