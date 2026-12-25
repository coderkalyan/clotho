// 6.19: a 4-state base allows names whose values are x or z.
module top;
  enum integer {IDLE, XX = 'x, ZZ = 'z, S1 = 'b01, S2} state;
  initial begin
    $display("%0d %0d %0d %0d %0d", IDLE, XX, ZZ, S1, S2);
    state = ZZ;
    $display("%b", state);
  end
endmodule
