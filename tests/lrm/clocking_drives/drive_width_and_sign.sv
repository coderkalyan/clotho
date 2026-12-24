// 14.16: the right-hand side is assigned to the type of the signal: the width of
// the signal sizes the addition, and a signed value is sign-extended (10.7).
module t;
  bit clk;
  logic [3:0] x = 15, y = 1;
  logic [4:0] sum;
  logic [7:0] ext;
  clocking cb @(posedge clk);
    output sum, ext;
  endclocking
  initial #5 clk = 1;
  initial begin
    @(cb);
    cb.sum <= x + y;
    cb.ext <= 4'sb1000;
    #1 $display("sum=%b", sum);
    $display("ext=%b", ext);
  end
endmodule
