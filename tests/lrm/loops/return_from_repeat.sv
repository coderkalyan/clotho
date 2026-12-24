// 12.8, 12.7.2: a repeat left by return has its full count on the next call.
module t;
  function automatic int runs_until(int limit);
    int runs;
    runs = 0;
    repeat (3)
      repeat (3) begin
        runs++;
        if (runs == limit) return runs;
      end
    return -1;
  endfunction

  initial begin
    $display("%0d", runs_until(2));
    $display("%0d", runs_until(9));
    $display("%0d", runs_until(10));
  end
endmodule
