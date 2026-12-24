// 16.4.3: a deferred assertion is a module_common_item, so it can stand in a generate block.
module top;
  bit [3:0] v = 4'b1111;
  for (genvar i = 0; i < 4; i++) begin : g
    a1: assert #0 (v[i]) else $display("bit %0d fail", i);
  end
  initial begin
    #1 v[2] = 0;
    #1 $finish;
  end
endmodule
