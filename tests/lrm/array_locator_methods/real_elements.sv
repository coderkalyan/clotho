// Real elements are compared as real, not as integers or bit patterns (7.12.1, 11.4.5).
module top;
  real q[$] = '{1.3, -1.1, 1.4, -1.4, 1.2, -1.2};
  // 0.0 and -0.0 are equal as real and differ in their bits.
  real u[$] = '{0.0, $bitstoreal(64'h8000_0000_0000_0000), 0.25};
  real r[$];
  initial begin
    r = q.min();
    $display("min %0.1f", r[0]);
    r = q.max();
    $display("max %0.1f", r[0]);
    r = u.unique();
    $display("unique %0d", r.size());
  end
endmodule
