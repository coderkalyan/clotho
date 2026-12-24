// 5.7.1: a based literal is signed only with the s designator, which changes the
// interpretation and not the bits.
module t;
  initial begin
    $display("bits %b %b", 8'd200, 8'sd200);
    $display("value %0d %0d", 8'd200, 8'sd200);
    $display("negative %b %b", 4'hf < 0, 4'shf < 0);
  end
endmodule
