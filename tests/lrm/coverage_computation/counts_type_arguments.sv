// 19.8, 19.11.3: get_coverage() of coverpoints and a cross whose instances have different
// numbers of bins. The return value is the average of the instances' percentages, neither
// that of the union of their bins nor the ratio of the summed bins.
module t;
  int vx, vy;
  int c, n;
  real r;
  covergroup cg (int xb, int yb);
    x: coverpoint vx { bins xbins[] = {[0:xb]}; }
    y: coverpoint vy { bins ybins[] = {[0:yb]}; }
    ab: cross x, y;
  endgroup
  cg cv1 = new(1, 2);
  cg cv2 = new(3, 6);
  initial begin
    cv1.sample();
    for (int i = 0; i < 3; i++) begin
      vx = i;
      vy = i;
      cv2.sample();
    end
    r = cg::x::get_coverage(c, n);
    $display("x %0d of %0d %0.2f", c, n, r);
    r = cg::ab::get_coverage(c, n);
    $display("ab %0d of %0d %0.2f", c, n, r);
    r = cg::get_coverage(c, n);
    $display("cg %0d of %0d %0.2f", c, n, r);
  end
endmodule
