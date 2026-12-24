// 6.21: a path reaches static variables only, so not the automatic one of a static block.
module top;
  initial begin : b
    automatic int a = 4;
    int d;
    d = a;
  end

  initial begin
    #1;
    $display("%0d", top.b.a);
  end
endmodule
