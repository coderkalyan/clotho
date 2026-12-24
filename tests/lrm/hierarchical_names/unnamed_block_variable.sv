// 6.21: a variable of an unnamed block does not belong to the named block around it.
module top;
  initial begin : b
    begin
      int x;
      x = 4;
    end
  end

  initial begin
    #1;
    $display("%0d", top.b.x);
  end
endmodule
