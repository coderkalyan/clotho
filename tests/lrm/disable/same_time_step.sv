// A block due to resume later in the current time step is still disabled, and the
// cancelled wake-up does not end the next delay. At 5, each block is either still to
// wake from #5 or already on #0; the disables, in the Active region, come before the
// #0 ends in both cases. The disabling process stands between p and q so that running
// the processes in source order, or in reverse, reaches both states (9.6.2, 4.4.2.3).
module top;
  initial begin : p
    begin : blk
      #5;
      #0 $display("p.blk finished");
    end
    #10 $display("p next delay ends at %0d", $time);
  end

  initial begin
    #5;
    disable p.blk;
    disable q.blk;
  end

  initial begin : q
    begin : blk
      #5;
      #0 $display("q.blk finished");
    end
    #11 $display("q next delay ends at %0d", $time);
  end
endmodule
