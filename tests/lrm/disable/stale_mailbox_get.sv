// A mailbox get() a disabled block was blocked in is terminated with it: a message
// put later stays in the mailbox (9.6.2).
module top;
  mailbox #(int) mb = new;
  int v;

  initial begin : p
    begin : blk
      mb.get(v);
      $display("get returned");
    end
    $display("after blk at %0d", $time);
  end

  initial begin
    #5 disable p.blk;
    #1 mb.put(7);
    #1 $display("messages: %0d", mb.num());
  end
endmodule
