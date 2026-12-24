// 12.8: break leaves the innermost loop around it. After an inner loop has
// ended, that is the outer loop again.
module t;
  initial begin
    for (int i = 0; i < 4; i++) begin
      for (int j = 0; j < 3; j++) begin
        if (j == 1) break;
        $display("inner %0d %0d", i, j);
      end
      if (i == 1) break;
      $display("outer %0d", i);
    end
    $display("done");
  end
endmodule
