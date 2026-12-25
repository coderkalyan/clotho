// Processes delayed in the same statement each hold their own value and target.
module t;
  int r [0:2];
  initial begin
    for (int i = 0; i < 3; i++)
      fork
        automatic int k = i;
        begin
          automatic int x;
          x = #5 10 * k + 1;
          r[k] = x;
        end
      join_none
    #6 $display("%0d %0d %0d", r[0], r[1], r[2]);
  end
endmodule
