// The name in a disable statement can select one instance of a loop generate block
// (9.6 Syntax 9-7, 23.6).
module top;
  for (genvar g = 0; g < 2; g++) begin : gen
    initial begin : p
      begin : blk
        #10 $display("gen[%0d] finished blk", g);
      end
      $display("gen[%0d] after blk at %0d", g, $time);
    end
  end

  initial
    #5 disable gen[1].p.blk;
endmodule
