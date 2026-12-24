// 11.4.12, 5.7.1: a based constant without a size is unsized as well.
module t;
  logic [3:0] a = 4'h3;
  logic [7:0] r;
  initial begin
    r = {'h5, a};
    $display("%h", r);
    r = {2{4'd5}};
    $display("%h", r);
  end
endmodule
