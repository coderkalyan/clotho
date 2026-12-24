// A blocking assignment suspended on its intra-assignment delay is part of the
// block's activity: once the block is disabled, x is not assigned (9.6.2, 4.9.3).
module top;
  int x;

  initial begin : p
    begin : blk
      x = #10 1;
    end
  end

  initial begin
    #5 disable p.blk;
    #10 $display("x=%0d", x);
  end
endmodule
