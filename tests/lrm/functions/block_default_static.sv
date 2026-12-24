// 6.21: a variable of a procedural block is static when no lifetime is given.
module top;
  initial
    for (int i = 0; i < 3; i++) begin
      int n;
      n++;
      $display("%0d", n);
    end
endmodule
