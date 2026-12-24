// blk is declared in p, so its simple name is not visible in another process (23.9).
module top;
  initial begin : p
    begin : blk
      #10 $display("blk finished");
    end
    $display("after blk at %0d", $time);
  end

  initial begin
    #5;
    disable blk;
    #1 $display("disabler continues at %0d", $time);
  end
endmodule
