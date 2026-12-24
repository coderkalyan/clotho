// The end event does not occur for a block that disables itself.
module top;
  bit [1:0] x;
  int i;
  covergroup cg @@(end top.blk);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  cg c = new;
  initial begin
    for (i = 0; i < 2; i++) begin : blk
      x = i + 1;
      if (i == 0) disable blk;
    end
    $display("disabled: %0.0f", c.is1.get_inst_coverage());
    $display("finished: %0.0f", c.is2.get_inst_coverage());
  end
endmodule
