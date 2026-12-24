// 11.4.14.2: slicing starts at the right; a short left-most block keeps its size, unpadded.
module top;
  logic [5:0] a = 6'b11_0101;
  logic [5:0] r;
  initial begin
    r = {<<4{a}};
    $display("short last block %b", r);
    r = {<<8{a}};
    $display("only a short block %b", r);
  end
endmodule
