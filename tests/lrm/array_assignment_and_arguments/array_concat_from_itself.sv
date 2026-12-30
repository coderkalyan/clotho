// 10.10, 7.10.4: a queue assigned from a concatenation of its own parts is read before it is resized.
module top;
  byte q [$] = '{8'h11, 8'h22, 8'h33};
  initial begin
    q = {q[1:$], q[0]};
    $display("rotated %0d: %h %h %h", q.size(), q[0], q[1], q[2]);
    q = {q[2], q, q[0]};
    $write("extended %0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
  end
endmodule
