// 12.8: continue skips the rest of the body and still runs the step.
module t;
  int visits;

  initial begin
    visits = 0;
    for (int i = 0; i < 4; i++) begin
      visits++;
      if (visits == 2) continue;
      $display("%0d", i);
    end
    $display("visits %0d", visits);
  end
endmodule
