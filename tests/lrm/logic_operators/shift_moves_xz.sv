// 11.4.10: a shift moves the x and z bits of its left operand like any others.
module t;
  logic [7:0] a = 8'b1xz001zx;
  initial begin
    $display("1xz001zx << 2: %b", a << 2);
    $display("1xz001zx >> 2: %b", a >> 2);
    $display("1xz001zx >>> 3: %b", a >>> 3);
  end
endmodule
