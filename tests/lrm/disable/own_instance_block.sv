// A block name used inside a module means the block of the same instance: u2 disables
// its own blk, not that of u1. u1 disables blk only at 50, when it is not executing
// (9.6.2, 23.6).
module sub #(parameter int ID = 0, parameter int STOP = 0);
  initial begin : p
    begin : blk
      #10 $display("u%0d finished blk", ID);
    end
    $display("u%0d after blk at %0d", ID, $time);
  end

  initial
    #STOP disable p.blk;
endmodule

module top;
  sub #(1, 50) u1();
  sub #(2, 5) u2();
endmodule
