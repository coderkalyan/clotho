// 6.21: the lifetime of a module is also the default for the variables of its
// procedural blocks.
module automatic top;
  initial
    for (int i = 0; i < 3; i++) begin
      int n;
      n++;
      $display("%0d", n);
    end
endmodule
