module top;
  bit [1:0][7:0] p;
  bit [15:0] q [$];
  initial begin
    p = 16'h1234;
    q = {p, "AB"};
    $display("%0d: %h %h", q.size(), q[0], q[1]);
    $finish;
  end
endmodule
