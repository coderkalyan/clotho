// 5.7.1: digits that need more bits than the size are truncated from the left.
module t;
  initial begin
    $display("h %b", 4'ha5);
    $display("inside a digit %b", 6'hf5);
    $display("d %b", 4'd21);
    $display("x lost %b", 4'bx0101);
    $display("x kept %b", 6'hx5);
  end
endmodule
