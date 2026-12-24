// 12.7.2: the whole count matters, not only its low 32 bits (zero here).
module t;
  int runs;

  initial begin
    runs = 0;
    repeat (64'h1_0000_0000) begin
      runs++;
      if (runs == 5) break;
    end
    $display("%0d", runs);
  end
endmodule
