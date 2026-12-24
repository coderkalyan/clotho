// 12.8: a loop inside a fork-join block can be controlled from inside that
// block, even when the block is itself in a loop.
module t;
  initial begin
    for (int i = 0; i < 2; i++)
      fork
        begin
          for (int j = 0; j < 4; j++) begin
            if (j == 0) continue;
            if (j == 2) break;
            $display("%0d %0d", i, j);
          end
          $display("end %0d", i);
        end
      join
    $display("done");
  end
endmodule
