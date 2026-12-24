// 12.7.2: an unsigned count with its top bit set is not negative.
module t;
  bit [2:0] n;
  int runs;

  initial begin
    n = 3'b110;
    runs = 0;
    repeat (n) runs++;
    $display("%0d", runs);
  end
endmodule
