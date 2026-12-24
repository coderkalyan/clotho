// 19.8, 19.11.3: the two arguments of get_coverage() receive the sums of the bins of all
// instances. The return value is the average of the instances' percentages, neither that
// of the union of their bins nor the ratio of the sums.
module t;
  int vx, vy;
  int c, n;
  real r;
  covergroup cg;
    x: coverpoint vx { bins xbins[] = {[0:1]}; }
    y: coverpoint vy { bins ybins[] = {[0:3]}; }
  endgroup
  cg cv1 = new;
  cg cv2 = new;
  initial begin
    cv1.sample();
    cv2.sample();
    vx = 1;
    vy = 1;
    cv2.sample();
    vy = 2;
    cv2.sample();
    r = cg::x::get_coverage(c, n);
    $display("x %0d of %0d %0.2f", c, n, r);
    r = cg::get_coverage(c, n);
    $display("cg %0d of %0d %0.2f", c, n, r);
  end
endmodule
