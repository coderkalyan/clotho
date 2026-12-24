// The index argument may be given alone; the iterator is then item (7.12, Syntax 7-5).
module top;
  int q[$] = '{9, 4, 6};
  int r[$];
  initial begin
    r = q.find(, pos) with (item.pos == 1);
    $display("size %0d value %0d", r.size(), r[0]);
  end
endmodule
