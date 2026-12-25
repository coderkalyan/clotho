// 7.12.5: mapping an empty queue gives an array without elements.
module top;
  int a[$];
  int r[$] = '{1, 2};
  initial begin
    r = a.map() with (item);
    $display("size=%0d", r.size());
  end
endmodule
