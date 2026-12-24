// 7.12.3, 7.12.4: in nested calls the inner item, and its index, are those of the inner array.
module top;
  logic [7:0] m[2][2] = '{'{5, 10}, '{15, 20}};
  int y;
  initial begin
    y = m.sum() with (item.sum() with (item));
    $display("item %0d", y);
    y = m.sum() with (item.sum() with (item * item.index));
    $display("index %0d", y);
  end
endmodule
