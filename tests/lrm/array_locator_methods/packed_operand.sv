// The locators operate on unpacked arrays, not on a vector (7.12.1).
module top;
  logic [3:0] v = 4'b0110;
  logic r[$];
  initial begin
    r = v.find(x) with (x == 1'b1);
    $display("size %0d", r.size());
  end
endmodule
