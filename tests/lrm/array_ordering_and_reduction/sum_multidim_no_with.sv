// 7.12.3: the elements are arrays, for which + is not defined; sum() does not flatten them.
module top;
  logic [7:0] m[2][2] = '{'{5, 10}, '{15, 20}};
  int y;
  initial begin
    y = m.sum();
    $display("item %0d", y);
    y = m.sum() with (item.sum() with (item * item.index));
    $display("index %0d", y);
  end
endmodule
