// Once the index method has another name, an int iterator has no index (7.12).
module top;
  int q[$] = '{9, 4, 6};
  int r[$];
  initial begin
    r = q.find(x, pos) with (x.index == 1);
    $display("size %0d value %0d", r.size(), r[0]);
  end
endmodule
