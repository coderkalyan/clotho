// A block event occurs each time the block executes.
module top;
  bit x;
  covergroup cg @@(begin top.blk);
    thrice: coverpoint x { option.at_least = 3; bins b = {1}; }
    four: coverpoint x { option.at_least = 4; bins b = {1}; }
  endgroup
  cg c = new;
  initial begin
    x = 1;
    repeat (3) begin : blk
      x = 1;
    end
    $display("thrice=%0.0f four=%0.0f", c.thrice.get_inst_coverage(), c.four.get_inst_coverage());
  end
endmodule
