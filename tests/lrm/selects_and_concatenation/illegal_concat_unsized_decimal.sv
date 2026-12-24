// 11.4.12: an unsized decimal constant is not allowed in a concatenation.
module t;
  logic [3:0] a = 4'h3;
  logic [7:0] r;
  initial begin
    r = {5, a};
    $display("%h", r);
    r = {2{4'd5}};
    $display("%h", r);
  end
endmodule
