// 12.8: continue applies to the innermost loop around it.
module t;
  initial
    for (int i = 0; i < 2; i++) begin
      for (int j = 0; j < 3; j++) begin
        if (j == 1) continue;
        $display("inner %0d %0d", i, j);
      end
      $display("outer %0d", i);
    end
endmodule
