// 9.3.5: a label on a statement other than a block puts a named block around it.
module top;
  initial begin
    choose: if (1) begin : yes
      int x;
      x = 5;
    end
  end

  initial begin
    #1;
    $display("%0d", top.choose.yes.x);
  end
endmodule
