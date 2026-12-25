// The iterator has the element's type, so arithmetic on it wraps at that width (7.12).
module top;
  bit [7:0] q[$] = '{8'd3, 8'd255};
  int r[$];
  initial begin
    r = q.find_index(x) with (x + 8'd1 == 8'd0);
    $display("size %0d index %0d", r.size(), r[0]);
  end
endmodule
