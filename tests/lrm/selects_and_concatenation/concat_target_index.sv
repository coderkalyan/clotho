// 4.9.3: the values from before the assignment determine its targets, so an
// index that the same concatenation assigns is read before it changes,
// whichever side of the select it stands on.
module t;
  logic [1:0] i;
  logic [3:0] v;
  initial begin
    i = 2'd2;
    v = 4'b0000;
    {i, v[i]} = 3'b00_1;
    $display("index first %0d %b", i, v);
    i = 2'd2;
    v = 4'b0000;
    {v[i], i} = 3'b1_01;
    $display("index last %0d %b", i, v);
  end
endmodule
