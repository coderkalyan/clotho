// 6.21: the initializer of a static variable in a block runs only once.
module top;
  initial
    for (int i = 0; i < 3; i++) begin
      static int n = 5;
      n++;
      $display("%0d", n);
    end
endmodule
