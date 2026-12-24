// 12.8: break inside a fork-join block cannot leave a loop outside it.
module t;
  initial begin
    for (int i = 0; i < 2; i++)
      fork
        begin
          if (i == 1) break;
          $display("end %0d", i);
        end
      join
    $display("done");
  end
endmodule
