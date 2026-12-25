// 12.8: break jumps out of the loop, so the step does not run again.
module t;
  int i;

  initial begin
    for (i = 0; i < 5; i++)
      if (i == 2) break;
    $display("%0d", i);
  end
endmodule
