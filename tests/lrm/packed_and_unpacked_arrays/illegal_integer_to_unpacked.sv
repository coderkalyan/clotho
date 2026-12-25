module top;
  bit a [8];
  initial begin
    a = 8'b11111111;
    $display("%b", a[0]);
  end
endmodule
