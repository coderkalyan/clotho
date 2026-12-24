// A range select follows the with clause and yields a queue (7.12, 7.10.1).
module top;
  int q[$] = '{4, 1, 4, 4};
  int r[$];
  initial begin
    r = q.find(x) with (x == 4)[0:1];
    $display("size %0d values %0d %0d", r.size(), r[0], r[1]);
  end
endmodule
