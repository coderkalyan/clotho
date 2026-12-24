// find requires a with clause (7.12.1).
module top;
  int q[$] = '{3, 0};
  int r[$];
  initial begin
    r = q.find();
    $display("size %0d", r.size());
  end
endmodule
