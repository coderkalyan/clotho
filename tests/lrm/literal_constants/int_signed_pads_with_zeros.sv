// 5.7.1: digits shorter than the size are padded with zeros, also when the s
// designator is present: it does not affect the bit pattern.
module t;
  initial begin
    $display("hex %b %0d", 8'shf, 8'shf);
    $display("binary %b %0d", 8'sb1, 8'sb1);
    $display("unsized %0d", 'shf);
  end
endmodule
