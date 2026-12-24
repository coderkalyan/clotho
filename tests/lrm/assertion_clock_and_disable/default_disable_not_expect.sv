// 16.15, 16.2: the default condition is for concurrent assertions; expect is not one of them.
module t;
  bit clk, low;
  bit hi = 1;
  default disable iff hi;
  always #5 clk = !clk;
  initial begin
    expect (@(posedge clk) low) else $display("fail at %0d", $time);
    $finish;
  end
  initial #22 begin
    $display("no verdict");
    $finish;
  end
endmodule
