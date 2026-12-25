// 10.9.2: a nested pattern for a queue or dynamic array member sets the size of that member.
module top;
  struct { byte q [$]; int n; byte d []; } s;
  initial begin
    s = '{'{5, 6}, 9, '{7}};
    $display("q size=%0d: %0d %0d", s.q.size(), s.q[0], s.q[1]);
    $display("n=%0d", s.n);
    $display("d size=%0d: %0d", s.d.size(), s.d[0]);
  end
endmodule
