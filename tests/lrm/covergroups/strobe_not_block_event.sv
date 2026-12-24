// strobe has no effect on a block event: the sample is taken at the event.
module top;
  bit [1:0] x;
  covergroup cg @@(begin top.blk);
    type_option.strobe = 1;
    is1: coverpoint x { bins b = {1}; }
    is3: coverpoint x { bins b = {3}; }
  endgroup
  cg c = new;
  initial begin
    #1;
    x = 1;
    begin : blk
      x = 2;
    end
    x = 3;
    #1;
    $display("1=%0.0f 3=%0.0f", c.is1.get_inst_coverage(), c.is3.get_inst_coverage());
  end
endmodule
