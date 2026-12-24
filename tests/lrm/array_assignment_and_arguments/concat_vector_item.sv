module top;
  int q [$];
  initial begin
    q = {1, {4'h1, 4'h2}, {2{4'h3}}};
    $display("%0d: %h %h %h", q.size(), q[0], q[1], q[2]);
    $finish;
  end
endmodule
