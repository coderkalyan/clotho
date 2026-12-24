// 4.9.3, 11.4.14.3: the values from before the assignment determine its targets, so an index that
// the same stream assigns is read before it changes.
module t;
  logic [1:0] i = 2;
  logic [3:0] v = 0;
  initial begin
    {>>{i, v[i]}} = 3'b00_1;
    $display("%0d %b", i, v);
  end
endmodule
