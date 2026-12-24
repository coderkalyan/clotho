// 23.9: a simple name does not reach into a block nested in the current scope.
module top;
  initial begin
    begin : b
      int x;
      x = 1;
    end
    $display("%0d", x);
  end
endmodule
