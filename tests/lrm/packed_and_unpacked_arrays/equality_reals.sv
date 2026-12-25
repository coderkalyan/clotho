module top;
  real a [2] = '{0.0, 1.5};
  real b [2] = '{-0.0, 1.5};
  initial begin
    $display("zeros %b %b", a == b, a != b);
    b[1] = 2.5;
    $display("different %b %b", a == b, a != b);
  end
endmodule
