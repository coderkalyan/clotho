// 5.7.1: ? is an alternative for the digit z in every base.
module t;
  initial begin
    $display("h %b", 8'h5?);
    $display("o %b", 6'o5?);
    $display("b %b", 4'b10?1);
    $display("leftmost %b", 8'b?1);
    $display("d %b", 8'd?);
    $display("sd %b", 16'sd? === 16'sbz);
  end
endmodule
