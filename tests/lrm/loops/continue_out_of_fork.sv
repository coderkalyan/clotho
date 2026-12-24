// 12.8: continue inside a fork-join block cannot control a loop outside it.
module t;
  initial begin
    for (int i = 0; i < 2; i++)
      fork
        begin
          if (i == 1) continue;
          $display("end %0d", i);
        end
      join
    $display("done");
  end
endmodule
