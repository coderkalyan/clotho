// A function can disable a block of a process that did not call it (9.6.2; the
// example in 25.7.4 disables tasks this way).
module top;
  function void stop();
    disable p.blk;
  endfunction

  initial begin : p
    begin : blk
      #10 $display("blk finished");
    end
    $display("after blk at %0d", $time);
  end

  initial
    #5 stop();
endmodule
