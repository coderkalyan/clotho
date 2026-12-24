// 11.4.7: a <-> b is ((a -> b) && (b -> a)). Each row holds one first operand
// and the results for second operands 0, 1, x and z.
module t;
  logic v[4] = '{1'b0, 1'b1, 1'bx, 1'bz};
  logic r[4];
  initial
    for (int i = 0; i < 4; i++) begin
      for (int j = 0; j < 4; j++) r[j] = v[i] <-> v[j];
      $display("%b <-> 01xz: %b%b%b%b", v[i], r[0], r[1], r[2], r[3]);
    end
endmodule
