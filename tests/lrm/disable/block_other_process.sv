// Disabling a block that another process is executing makes that process jump to
// the statement after the block at once; the disabling process goes on (9.6.2,
// example 3).
module top;
  initial begin : p
    begin : blk
      #10 $display("blk finished");
    end
    $display("after blk at %0d", $time);
  end

  initial begin
    #5;
    disable p.blk;
    #1 $display("disabler continues at %0d", $time);
  end
endmodule
