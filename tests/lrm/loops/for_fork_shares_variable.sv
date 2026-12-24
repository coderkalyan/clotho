// 12.7.1, 9.3.2: the loop has one variable, not one per iteration, so processes
// that start after the loop all read its final value.
module t;
  initial
    for (int j = 1; j <= 3; ++j)
      fork
        automatic int k = j;
        begin
          automatic int m = j;
          #k $display("%0d %0d", k, m);
        end
      join_none
endmodule
