// 12.8: continue can only be used in a loop.
module t;
  int n;

  initial begin
    n = 0;
    if (n == 0) continue;
    $display("done");
  end
endmodule
