// 12.7.1: the body can change the loop variable, and the next test sees it.
module t;
  initial
    for (int i = 0; i < 10; i++) begin
      $display("%0d", i);
      i += 3;
    end
endmodule
