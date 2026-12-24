// Each module instance has its own named blocks: disabling the block of one instance
// leaves the other instance alone (9.6.2, 23.6).
module sub #(parameter int ID = 0);
  initial begin : p
    begin : blk
      #10 $display("u%0d finished blk", ID);
    end
    $display("u%0d after blk at %0d", ID, $time);
  end
endmodule

module top;
  sub #(1) u1();
  sub #(2) u2();

  initial
    #5 disable u1.p.blk;
endmodule
