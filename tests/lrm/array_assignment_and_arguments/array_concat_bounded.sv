// 10.10: elements beyond the bound of a bounded queue are ignored, with a warning.
module top;
  byte a [3] = '{8'h11, 8'h22, 8'h33};
  byte q [$:2];
  initial begin
    q = {a, 8'h44, 8'h55};
    $display("%0d: %h %h %h", q.size(), q[0], q[1], q[2]);
  end
endmodule
