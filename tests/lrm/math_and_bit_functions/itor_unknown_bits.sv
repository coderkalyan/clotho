// 6.12.1, 20.5: each x or z bit alone is taken as zero on conversion to real.
module top;
  logic [3:0] v;
  initial begin
    v = 4'b1x1z;
    $display("some unknown %0.3f", $itor(v));
    v = 4'bxxxx;
    $display("all unknown %0.3f", $itor(v));
  end
endmodule
