// 11.3.6: an integer assigned to a real yields a real, so the division is real.
module top;
  real q, r;
  initial begin
    r = (q = 7) / 2;
    $display("r=%4.2f q=%4.2f", r, q);
  end
endmodule
