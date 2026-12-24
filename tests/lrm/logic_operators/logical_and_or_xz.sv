// 11.4.7: && and || give x only when the result is ambiguous. Each row holds
// one first operand and the results for second operands 0, 1, x and z.
module t;
  logic v[4] = '{1'b0, 1'b1, 1'bx, 1'bz};
  initial begin
    for (int i = 0; i < 4; i++)
      $display("%b && 01xz: %b%b%b%b", v[i], v[i] && v[0], v[i] && v[1], v[i] && v[2], v[i] && v[3]);
    for (int i = 0; i < 4; i++)
      $display("%b || 01xz: %b%b%b%b", v[i], v[i] || v[0], v[i] || v[1], v[i] || v[2], v[i] || v[3]);
  end
endmodule
