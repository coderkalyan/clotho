// 12.7.1, 9.3.5: the label names the loop's implicit block and adds no other.
module t;
  initial
    scan: for (int i = 0; i < 1; i++) begin : body
      $display("%m");
    end
endmodule
