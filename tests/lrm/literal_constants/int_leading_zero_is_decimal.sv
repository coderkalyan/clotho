// 5.7.1: a sequence of digits without a base is decimal, leading zeros or not.
module t;
  initial begin
    $display("simple %0d", 010);
    $display("based %0d", 8'd010);
  end
endmodule
