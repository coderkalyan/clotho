// The legal twin of index_old_name: the index method is called by its new name (7.12).
module top;
  int q[$] = '{9, 4, 6};
  int r[$];
  initial begin
    r = q.find(x, pos) with (x.pos == 1);
    $display("size %0d value %0d", r.size(), r[0]);
  end
endmodule
