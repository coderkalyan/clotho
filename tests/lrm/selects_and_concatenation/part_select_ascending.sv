// 11.5.1: in a vector declared [0:15] a part-select runs from the lower
// address, which is the more significant one.
module t;
  logic [0:15] v = 16'h1234;
  initial begin
    $display("read %h", v[4:7]);
    v[8:11] = 4'hF;
    $display("write %h", v);
  end
endmodule
