// 6.21: a path reaches the static variable of a block that has an automatic one too.
module top;
  initial begin : b
    automatic int a = 4;
    int d;
    d = a;
  end

  initial begin
    #1;
    $display("%0d", top.b.d);
  end
endmodule
