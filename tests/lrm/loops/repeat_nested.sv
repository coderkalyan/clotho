// 12.7.2: a repeat inside another counts separately from it.
module t;
  int runs;

  initial begin
    runs = 0;
    repeat (2)
      repeat (3) runs++;
    $display("%0d", runs);
  end
endmodule
