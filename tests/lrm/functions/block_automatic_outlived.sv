// 6.21: each entry to the block creates a new automatic variable, which lives as
// long as the process forked in the block.
module top;
  initial
    for (int i = 1; i <= 3; i++) begin
      automatic int k = i;
      fork
        #k $display("%0d", k);
      join_none
    end
endmodule
