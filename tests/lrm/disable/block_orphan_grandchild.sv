// Disabling a block ends all activity enabled within it, including a grandchild
// whose own parent process has already ended (9.6.2).
module top;
  initial begin : p
    begin : blk
      fork
        begin
          fork
            #10 $display("grandchild finished");
          join_none
        end
      join_none
      #100 $display("blk finished");
    end
    $display("after blk at %0d", $time);
  end

  initial
    #5 disable p.blk;
endmodule
