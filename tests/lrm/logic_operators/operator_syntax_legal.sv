module t;
  logic [3:0] a = 4'b0110, b = 4'b0011;
  initial begin
    $display("%b", ~(a & b));
  end
endmodule
